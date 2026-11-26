//------------------------------------------------------------------------
// VocalProcessor - plug-in factory
//------------------------------------------------------------------------

#include "VocalProcessorController.h"
#include "VocalProcessorIDs.h"
#include "VocalProcessorProcessor.h"
#include "version.h"

#include "public.sdk/source/main/pluginfactory.h"

#define stringPluginName "VocalProcessor"

using namespace Steinberg::Vst;
using namespace VocalProcessor;

//------------------------------------------------------------------------
BEGIN_FACTORY_DEF (stringCompanyName, "https://github.com/", "mailto:aecobley@googlemail.com")

	// An effect: telephones, radios and loud hailers are distortion and
	// band-limiting more than anything, which is the list a host should
	// file it under.
	DEF_CLASS2 (INLINE_UID_FROM_FUID (kProcessorUID),
	            PClassInfo::kManyInstances,
	            kVstAudioEffectClass,
	            stringPluginName,
	            Vst::kDistributable,
	            PlugType::kFxDistortion,
	            FULL_VERSION_STR,
	            kVstVersionString,
	            Processor::createInstance)

	DEF_CLASS2 (INLINE_UID_FROM_FUID (kControllerUID),
	            PClassInfo::kManyInstances,
	            kVstComponentControllerClass,
	            stringPluginName "Controller",
	            0,
	            "",
	            FULL_VERSION_STR,
	            kVstVersionString,
	            Controller::createInstance)

END_FACTORY
