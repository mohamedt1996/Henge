/* The Metal shader compiler plugin of Apple's paravirtual GPU (libAppleParavirtCompilerPluginIOGPUFamily.dylib).
 *
 * Apple ships its own only inside cloudOS's shared cache, from where it cannot be loaded into another OS. This one does the
 * same job with the iPad's own libraries: MTLCompilerService hands it a shader's AIR module, and it answers with a metallib
 * holding that module, downgraded to the version the host's GPU asks for. The host (reims-vgpu) translates it to SPIR-V.
 *
 * After VPhoneGuestComponents/GraphicLoader/main.mm of vphone-cli (github.com/Lakr233/vphone-cli), which worked out the
 * interface. MIT License, Copyright (c) 2026 @Lakr233:
 *   Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation
 *   files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy,
 *   modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the
 *   Software is furnished to do so, subject to the following conditions: The above copyright notice and this permission notice
 *   shall be included in all copies or substantial portions of the Software. THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY
 *   OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR
 *   PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 *   LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR
 *   THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 *
 * Plain C, with no function pointers of its own: the machine code then is the same for arm64 and arm64e (build.py).
 * OpenGL ES shaders are refused with an error (vphone-cli's GLESAIR.mm completes them; not taken over yet). */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

void *malloc(size_t);
void *calloc(size_t, size_t);
void free(void *);
void *memcpy(void *, const void *, size_t);

/* libLLVM.dylib and libGPUCompiler.dylib, both in MTLCompilerService already. */
void LLVMDisposeMemoryBuffer(void *buffer);
const char *LLVMGetBufferStart(void *buffer);
size_t LLVMGetBufferSize(void *buffer);
void *LLVMExtraMakeSharedModule(void *module);
void LLVMExtraDisposeSharedModule(void *module);
unsigned LLVMGetNamedMetadataNumOperands(void *module, const char *name);
void LLVMGetNamedMetadataOperands(void *module, const char *name, void **out);
unsigned LLVMGetMDNodeNumOperands(void *value);
void LLVMGetMDNodeOperands(void *value, void **out);
const char *LLVMGetValueName2(void *value, size_t *length);
void *MTLGPUCompilerCreate(int version);
void MTLGPUCompilerDestroy(void *compiler);
int MTLDowngradeAIRModule(void *module, const char *triple, int flags);
void *MTLMetalLibCreateExecutableWithTriple(void *module, const char *entry);
void *MTLMetalFunctionCreate(void *module, const char *entry);
void MTLMetalLibInsertFunction(void *library, void *function);
void *MTLWriteMetalLibToMemoryBuffer(void *library);

#define EXPORT __attribute__((visibility("default")))

typedef struct { const char *triple; } TargetInfo;
typedef struct { void *gpu, *reply; const char *triple; } Compiler;

/* The shader's entry function: the first operand of the first air.vertex, air.fragment or air.kernel node. NULL: none
   (a library without one). The caller frees it. */
static char *entry_name(void *module)
{
    static const char kinds[3][16] = { "air.vertex", "air.fragment", "air.kernel" };
    for (int i = 0; i < 3; i++) {
        unsigned n = LLVMGetNamedMetadataNumOperands(module, kinds[i]);
        if (!n) continue;
        void **nodes = calloc(n, sizeof *nodes), **ops = NULL;
        char *name = NULL;
        if (nodes) LLVMGetNamedMetadataOperands(module, kinds[i], nodes);
        unsigned m = nodes && nodes[0] ? LLVMGetMDNodeNumOperands(nodes[0]) : 0;
        if (m && (ops = calloc(m, sizeof *ops))) {
            LLVMGetMDNodeOperands(nodes[0], ops);
            size_t len = 0;
            const char *s = ops[0] ? LLVMGetValueName2(ops[0], &len) : NULL;
            if (s && len && (name = malloc(len + 1))) {
                memcpy(name, s, len);
                name[len] = 0;
            }
        }
        free(ops);
        free(nodes);
        if (name) return name;
    }
    return NULL;
}

EXPORT void *MTLCompilerCreate(const TargetInfo *info, uint64_t version)
{
    if (version != 8) return NULL; /* iOS 26 and 27 */
    Compiler *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    c->triple = info->triple;
    c->gpu = MTLGPUCompilerCreate(1);
    if (!c->gpu) { free(c); return NULL; }
    return c;
}

/* false: done (or nothing to do); true: *error says why not. */
EXPORT bool MTLCompilerBuildRequestWithOptions(Compiler *c, const void *input, size_t input_size, unsigned flags, void *module,
                                               const void **code, size_t *code_size, const void **reflection, size_t *reflection_size,
                                               const void **debug, size_t *debug_size, const char **error)
{
    (void)input; (void)input_size; (void)flags;
    c->reply = NULL;
    if (!module) { *error = "null module"; return true; }
    if (!LLVMGetNamedMetadataNumOperands(module, "air.version")) { /* the calls below read it unchecked */
        *error = "this GPU has no OpenGL ES shaders";
        return true;
    }
    if (!MTLDowngradeAIRModule(module, c->triple, 0)) { *error = NULL; return false; }
    void *shared = LLVMExtraMakeSharedModule(module);
    char *entry = entry_name(module);
    void *library = MTLMetalLibCreateExecutableWithTriple(shared, entry ? entry : "");
    if (library) {
        MTLMetalLibInsertFunction(library, MTLMetalFunctionCreate(shared, entry));
        c->reply = MTLWriteMetalLibToMemoryBuffer(library);
    }
    LLVMExtraDisposeSharedModule(shared);
    free(entry);
    if (!c->reply) { *error = library ? "failed to write metallib" : "failed to create metallib"; return true; }
    *code = LLVMGetBufferStart(c->reply);
    *code_size = LLVMGetBufferSize(c->reply);
    *reflection = NULL; *reflection_size = 0;
    *debug = NULL; *debug_size = 0;
    *error = NULL;
    return false;
}

EXPORT void MTLCompilerReleaseReply(Compiler *c)
{
    if (!c || !c->reply) return;
    LLVMDisposeMemoryBuffer(c->reply);
    c->reply = NULL;
}

EXPORT void MTLCompilerDelete(Compiler *c)
{
    if (!c) return;
    MTLCompilerReleaseReply(c);
    MTLGPUCompilerDestroy(c->gpu);
    free(c);
}
