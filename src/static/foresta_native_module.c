#include "boot.h"

#include "porpoise/native_module.h"

extern u32 entry(void);

static void ForestaModuleProlog(void)
{
  HotStartEntry = (void*)&entry;
}

/* foresta.rel stores module ID 1 in its big-endian REL header. */
static const PorpoiseNativeModuleDescriptor ForestaNativeModule =
  PORPOISE_NATIVE_MODULE_DESCRIPTOR(1, "foresta", ForestaModuleProlog, nullptr, nullptr);

BOOL RegisterForestaNativeModule(void)
{
  return PorpoiseRegisterNativeModule(&ForestaNativeModule);
}
