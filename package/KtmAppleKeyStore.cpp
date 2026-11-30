// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// Minimal AppleKeyStore IOService for the ktm bring-up.
//
// MobileKeyBag's MKBEventsRegister() calls IOServiceMatching("AppleKeyStore")
// and then registers an IOGeneralInterest notification on the first match; it
// returns NULL when that lookup fails, and liveactivitiesd asserts on NULL.
// The original provider is com.apple.driver.AppleSEPKeyStore, which needs the
// SEP hardware this platform does not have, so publish only the service
// identity and interest-notification endpoint. Registration never posts an
// event, so callers see a live token and no keybag notifications.
//
// The user client does not implement keybag operations. It accepts every
// selector, zero-fills declared outputs and records one entry per distinct
// (pid, selector, argument shape) with a repeat count, so one device run shows
// which keybagd calls come next and how large their structures are.

#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <kern/locks.h>
#include <mach/kmod.h>
#include <pexpert/pexpert.h>
#include <sys/errno.h>

extern "C" {
extern kmod_info_t g_kernel_kmod_info;
void ktm_keystore_static_init() __asm__("__GLOBAL__sub_I_KtmAppleKeyStore.cpp");
int proc_selfpid(void);
}

struct KtmAppleKeyStoreCall {
    uint32_t selector;
    uint32_t scalar_in;
    uint32_t struct_in;
    uint32_t scalar_out;
    uint32_t struct_out;
    uint32_t struct_out_descriptor;
    int pid;
    unsigned count;
};

static constexpr unsigned kKtmAppleKeyStoreCallSlots = 12;
static KtmAppleKeyStoreCall ktm_apple_keystore_calls[kKtmAppleKeyStoreCallSlots];
static unsigned ktm_apple_keystore_call_count;
static unsigned ktm_apple_keystore_call_total;
static unsigned ktm_aks_lock_state;
static unsigned ktm_aks_passcode_state;
static LCK_GRP_DECLARE(ktm_apple_keystore_call_group, "ktm keystore calls");
static LCK_SPIN_DECLARE(ktm_apple_keystore_call_lock, &ktm_apple_keystore_call_group);

class AppleKeyStoreUserClient : public IOUserClient {
    OSDeclareDefaultStructors(AppleKeyStoreUserClient)

public:
    IOReturn externalMethod(uint32_t selector, IOExternalMethodArguments *arguments,
                            IOExternalMethodDispatch *dispatch, OSObject *target,
                            void *reference) override;
};

OSDefineMetaClassAndStructors(AppleKeyStoreUserClient, IOUserClient)

IOReturn
AppleKeyStoreUserClient::externalMethod(uint32_t selector, IOExternalMethodArguments *arguments,
                                        IOExternalMethodDispatch *, OSObject *, void *)
{
    const int pid = proc_selfpid();
    const uint32_t scalar_in = arguments ? arguments->scalarInputCount : 0;
    const uint32_t struct_in = arguments ? arguments->structureInputSize : 0;
    const uint32_t scalar_out = arguments ? arguments->scalarOutputCount : 0;
    const uint32_t struct_out = arguments ? arguments->structureOutputSize : 0;
    const uint32_t struct_out_descriptor = arguments ? arguments->structureOutputDescriptorSize : 0;

    lck_spin_lock(&ktm_apple_keystore_call_lock);
    KtmAppleKeyStoreCall *slot = nullptr;
    for (unsigned index = 0; index < ktm_apple_keystore_call_count; index++) {
        KtmAppleKeyStoreCall &candidate = ktm_apple_keystore_calls[index];
        if (candidate.selector == selector && candidate.scalar_in == scalar_in &&
            candidate.struct_in == struct_in && candidate.scalar_out == scalar_out &&
            candidate.struct_out == struct_out &&
            candidate.struct_out_descriptor == struct_out_descriptor && candidate.pid == pid) {
            slot = &candidate;
            break;
        }
    }
    if (slot) {
        slot->count++;
    } else if (ktm_apple_keystore_call_count < kKtmAppleKeyStoreCallSlots) {
        ktm_apple_keystore_calls[ktm_apple_keystore_call_count++] = (struct KtmAppleKeyStoreCall){
            .selector = selector, .scalar_in = scalar_in, .struct_in = struct_in,
            .scalar_out = scalar_out, .struct_out = struct_out,
            .struct_out_descriptor = struct_out_descriptor, .pid = pid, .count = 1,
        };
    }
    ktm_apple_keystore_call_total++;
    lck_spin_unlock(&ktm_apple_keystore_call_lock);

    // Answer only the two scalar lock-state selectors observed in R80, using
    // boot-arg values so a value sweep needs only a boot image rebuild.
    // Everything else stays read-only: success without declared outputs,
    // unsupported when the caller expects data we cannot provide.
    if (arguments && arguments->scalarOutput) {
        if (selector == 7 && scalar_in == 1 && scalar_out == 1 && !struct_in &&
            !struct_out && !struct_out_descriptor) {
            arguments->scalarOutput[0] = ktm_aks_lock_state;
            return kIOReturnSuccess;
        }
        if (selector == 14 && !scalar_in && scalar_out == 1 && !struct_out &&
            !struct_out_descriptor) {
            arguments->scalarOutput[0] = ktm_aks_passcode_state;
            return kIOReturnSuccess;
        }
    }
    const bool has_outputs = scalar_out || struct_out || struct_out_descriptor;
    return has_outputs ? kIOReturnUnsupported : kIOReturnSuccess;
}

class AppleKeyStore : public IOService {
    OSDeclareDefaultStructors(AppleKeyStore)

public:
    bool start(IOService *provider) override;
    IOReturn newUserClient(task_t owningTask, void *securityID, UInt32 type,
                           OSDictionary *properties, IOUserClient **handler) override;
};

OSDefineMetaClassAndStructors(AppleKeyStore, IOService)

bool
AppleKeyStore::start(IOService *provider)
{
    if (!IOService::start(provider)) {
        return false;
    }
    registerService();
    return true;
}

IOReturn
AppleKeyStore::newUserClient(task_t owningTask, void *securityID, UInt32 type,
                             OSDictionary *properties, IOUserClient **handler)
{
    if (!handler) {
        return kIOReturnBadArgument;
    }
    auto *client = OSTypeAlloc(AppleKeyStoreUserClient);
    if (!client) {
        return kIOReturnNoMemory;
    }
    if (!client->initWithTask(owningTask, securityID, type, properties) ||
        !client->attach(this) || !client->start(this)) {
        client->detach(this);
        client->release();
        return kIOReturnError;
    }
    *handler = client;
    return kIOReturnSuccess;
}

extern "C" int ktm_apple_keystore_state;
static IOService *ktm_apple_keystore_service;

extern "C" int
ktm_publish_apple_keystore(void)
{
    if (__atomic_load_n(&ktm_apple_keystore_state, __ATOMIC_ACQUIRE) > 0) {
        return 0;
    }
    void *handle = OSMetaClass::preModLoad(g_kernel_kmod_info.name);
    if (!handle) {
        return ENOMEM;
    }
    ktm_keystore_static_init();
    if (OSMetaClass::postModLoad(handle) != KERN_SUCCESS) {
        return ENXIO;
    }

    unsigned configured = 0;
    if (PE_parse_boot_argn("ktm-aks-s7", &configured, sizeof(configured))) {
        ktm_aks_lock_state = configured;
    }
    configured = 0;
    if (PE_parse_boot_argn("ktm-aks-s14", &configured, sizeof(configured))) {
        ktm_aks_passcode_state = configured;
    }

    const auto object = OSSharedPtr<OSObject>(OSMetaClass::allocClassWithName("AppleKeyStore"),
                                              OSNoRetain);
    auto *service = OSDynamicCast(IOService, object.get());
    auto *provider = IOService::getResourceService();
    if (!service || !provider || !service->init() || !service->attach(provider)) {
        return ENODEV;
    }
    if (!service->start(provider)) {
        service->detach(provider);
        return EIO;
    }
    service->retain();
    ktm_apple_keystore_service = service;
    __atomic_store_n(&ktm_apple_keystore_state, 1, __ATOMIC_RELEASE);
    return 0;
}

extern "C" void
ktm_apple_keystore_call_report(char *line, size_t capacity)
{
    if (!line || !capacity) {
        return;
    }
    lck_spin_lock(&ktm_apple_keystore_call_lock);
    const unsigned count = ktm_apple_keystore_call_count;
    const unsigned total = ktm_apple_keystore_call_total;
    KtmAppleKeyStoreCall calls[kKtmAppleKeyStoreCallSlots];
    memcpy(calls, ktm_apple_keystore_calls, sizeof(calls));
    lck_spin_unlock(&ktm_apple_keystore_call_lock);

    int length = snprintf(line, capacity, "n=%u c=%u", count, total);
    for (unsigned index = 0; index < count && index < kKtmAppleKeyStoreCallSlots; index++) {
        if (length < 0 || (size_t)length >= capacity) {
            break;
        }
        const KtmAppleKeyStoreCall call = calls[index];
        const int appended = snprintf(line + length, capacity - (size_t)length,
            " %d:%u/%u/%u/%u/%u/%u:%u", call.pid, call.selector, call.scalar_in,
            call.struct_in, call.scalar_out, call.struct_out, call.struct_out_descriptor,
            call.count);
        if (appended < 0) {
            break;
        }
        length += appended;
    }
}

extern "C" int ktm_apple_keystore_state = 0;
