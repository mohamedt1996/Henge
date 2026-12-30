#!/bin/bash
# iig, then the member-function cast made right for upstream clang: without Apple's __builtin_load_member_function_pointer the
# generated fallback reuses a member pointer's signature as a function pointer's, and every _Impl call fails authentication.
"$(dirname "$(readlink -f "$0")")/iig.real" "$@" || exit
while [ $# -gt 0 ]; do [ "$1" = --impl ] && out=$2; shift; done
[ -n "$out" ] && [ -f "$out" ] && python3 - "$out" <<'P'
import sys
p=sys.argv[1]; s=open(p).read()
old="#define SimpleMemberFunctionCast(cfnty, self, func) ({ union { typeof(func) memfun; cfnty cfun; } pair; pair.memfun = func; pair.cfun; })"
new="#if __has_feature(ptrauth_calls)\n#include <ptrauth.h>\n#define SimpleMemberFunctionCast(cfnty, self, func) ({ union { __typeof__(func) memfun; cfnty cfun; } pair; pair.memfun = func; ptrauth_auth_and_resign(pair.cfun, ptrauth_key_function_pointer, ptrauth_type_discriminator(__typeof__(func)), ptrauth_key_function_pointer, ptrauth_function_pointer_type_discriminator(cfnty)); })\n#else\n"+old+"\n#endif"
if old in s and new not in s: open(p,'w').write(s.replace(old,new))
P
exit 0
