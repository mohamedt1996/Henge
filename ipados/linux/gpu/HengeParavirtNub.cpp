// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// HengeParavirtNub: the nub Apple's paravirtual GPU drivers start on. AppleParavirtGPUIOGPUFamily and AppleParavirtIOSurface match
// an AppleARMIODevice and take their register window and their interrupt from it through IOKit; ArmDTPlatform's arm-io nubs are
// IOPlatformDevice, and no driver here gives IOKit the GIC's interrupts. So on each of the two nodes DarwinBoot makes from the FDT
// (FdtAdt.c: /arm-io/gfx and /arm-io/iosurface-mapper, only when the VM has the GPU) this driver publishes an AppleARMIODevice of
// AppleARMPlatform's with the node's properties and memory, and is the interrupt controller of its one interrupt: the SPI in
// "droidvm,intid", which is ArmCpu's (edge: the VMM pulses it for each interrupt the device raises).
#include <IOKit/IOInterruptController.h>
#include <IOKit/IOInterrupts.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOPlatformExpert.h>
#include <libkern/c++/OSData.h>
#include <libkern/c++/OSMetaClass.h>
#include <libkern/c++/OSSymbol.h>

extern "C" IOReturn armcpu_spi_attach(uint32_t intid, bool edge, void (*handler)(void *), void *context, uint32_t *readback,
                                      uint64_t *router);
extern "C" IOReturn armcpu_spi_set_enabled(uint32_t intid, bool enabled);

class HengeParavirtNub : public IOInterruptController {
    OSDeclareDefaultStructors(HengeParavirtNub)
    uint32_t fIntid = 0;
    bool fAttached = false;

    static void dispatch(void *context);
    IOService *publish(IOService *provider, const OSSymbol *controller);

public:
    bool start(IOService *provider) override;
    IOReturn handleInterrupt(void *refCon, IOService *nub, int source) override;
    bool vectorCanBeShared(IOInterruptVectorNumber number, IOInterruptVector *vector) override;
    int getVectorType(IOInterruptVectorNumber number, IOInterruptVector *vector) override;
    void initVector(IOInterruptVectorNumber number, IOInterruptVector *vector) override;
    void disableVectorHard(IOInterruptVectorNumber number, IOInterruptVector *vector) override;
    void enableVector(IOInterruptVectorNumber number, IOInterruptVector *vector) override;
};
OSDefineMetaClassAndStructors(HengeParavirtNub, IOInterruptController)

bool HengeParavirtNub::start(IOService *provider)
{
    if (!IOInterruptController::start(provider)) {
        return false;
    }
    OSData *intid = OSDynamicCast(OSData, provider->getProperty("droidvm,intid"));
    OSArray *memory = provider->getDeviceMemory();
    if (intid == nullptr || intid->getLength() != sizeof(fIntid) || memory == nullptr || memory->getCount() == 0) {
        IOLog("HengeParavirtNub: %s has no interrupt or no registers\n", provider->getName());
        return false;
    }
    fIntid = *static_cast<const uint32_t *>(intid->getBytesNoCopy());
    vectors = IONewZero(IOInterruptVector, 1);
    if (vectors == nullptr || (vectors[0].interruptLock = IOLockAlloc()) == nullptr) {
        return false;
    }
    char text[32];
    snprintf(text, sizeof(text), "HengeParavirtNub%u", fIntid);
    const OSSymbol *name = OSSymbol::withCString(text);
    if (name == nullptr || getPlatform()->registerInterruptController(const_cast<OSSymbol *>(name), this) != kIOReturnSuccess) {
        IOLog("HengeParavirtNub: %s: no interrupt controller\n", provider->getName());
        OSSafeReleaseNULL(name);
        return false;
    }
    IOService *nub = publish(provider, name);
    name->release();
    if (nub == nullptr) {
        IOLog("HengeParavirtNub: %s: no AppleARMIODevice\n", provider->getName());
        return false;
    }
    IOLog("HengeParavirtNub: %s, INTID %u\n", provider->getName(), fIntid);
    nub->registerService();
    nub->release();
    return true;
}

// The AppleARMIODevice, attached here and not registered yet; a reference is the caller's.
IOService *HengeParavirtNub::publish(IOService *provider, const OSSymbol *controller)
{
    OSObject *object = OSMetaClass::allocClassWithName("AppleARMIODevice");
    IOService *nub = OSDynamicCast(IOService, object);
    OSDictionary *properties = provider->dictionaryWithProperties();
    IOInterruptVectorNumber vector = 0;
    OSData *specifier = OSData::withBytes(&vector, sizeof(vector));
    const OSObject *names[] = {controller};
    const OSObject *specifiers[] = {specifier};
    OSArray *controllers = OSArray::withObjects(names, 1);
    OSArray *numbers = specifier != nullptr ? OSArray::withObjects(specifiers, 1) : nullptr;
    bool ready = false;
    if (nub != nullptr && properties != nullptr && controllers != nullptr && numbers != nullptr) {
        properties->setObject(gIOInterruptControllersKey, controllers);
        properties->setObject(gIOInterruptSpecifiersKey, numbers);
        ready = nub->init(properties);
    }
    if (ready) {
        nub->setName(provider->getName());
        nub->setDeviceMemory(provider->getDeviceMemory());
        ready = nub->attach(this);
    }
    OSSafeReleaseNULL(numbers);
    OSSafeReleaseNULL(controllers);
    OSSafeReleaseNULL(specifier);
    OSSafeReleaseNULL(properties);
    if (!ready) {
        OSSafeReleaseNULL(object);
        return nullptr;
    }
    return nub;
}

// In the interrupt, before ArmCpu's EOI (IOInterruptController::handleInterrupt's steps for the one vector).
void HengeParavirtNub::dispatch(void *context)
{
    HengeParavirtNub *self = static_cast<HengeParavirtNub *>(context);
    IOInterruptVector *vector = &self->vectors[0];
    vector->interruptActive = 1;
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (!vector->interruptDisabledSoft && vector->interruptRegistered) {
        vector->handler(vector->target, vector->refCon, vector->nub, vector->source);
    } else {
        // Soft disabled: masked until enableInterrupt, which sees interruptDisabledHard and calls enableVector.
        vector->interruptDisabledHard = 1;
        armcpu_spi_set_enabled(self->fIntid, false);
    }
    vector->interruptActive = 0;
}

IOReturn HengeParavirtNub::handleInterrupt(void *, IOService *, int)
{
    return kIOReturnSuccess;   // ArmCpu dispatches the line itself
}

bool HengeParavirtNub::vectorCanBeShared(IOInterruptVectorNumber, IOInterruptVector *)
{
    return false;
}

int HengeParavirtNub::getVectorType(IOInterruptVectorNumber, IOInterruptVector *)
{
    return kIOInterruptTypeEdge;
}

void HengeParavirtNub::initVector(IOInterruptVectorNumber, IOInterruptVector *)
{
    if (!fAttached) {
        IOReturn result = armcpu_spi_attach(fIntid, true, &HengeParavirtNub::dispatch, this, nullptr, nullptr);
        if (result != kIOReturnSuccess) {
            IOLog("HengeParavirtNub: attach INTID %u: 0x%x\n", fIntid, result);
            return;
        }
        fAttached = true;
    }
    armcpu_spi_set_enabled(fIntid, false);   // a vector starts hard disabled, until enableVector
}

void HengeParavirtNub::disableVectorHard(IOInterruptVectorNumber, IOInterruptVector *)
{
    if (fAttached) {
        armcpu_spi_set_enabled(fIntid, false);
    }
}

void HengeParavirtNub::enableVector(IOInterruptVectorNumber, IOInterruptVector *)
{
    if (fAttached) {
        armcpu_spi_set_enabled(fIntid, true);
    }
}
