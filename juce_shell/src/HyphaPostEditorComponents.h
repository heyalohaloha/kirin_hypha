#pragma once

// Included only by PluginEditor.h.
#if ! KIRIN_HYPHA_PRE_DISPLAY
 #include "HyphaSpectrumComponent.h"
 #include "HyphaPerceptualComponent.h"
 #include "HyphaAbsoluteComponent.h"
 #include "HyphaAttackComponent.h"
 #include "HyphaReferenceComponent.h"
#include "HyphaVersionBlindScreen.h"
 #include "HyphaReferencePreparationWatch.h"
 #include "HyphaReferenceAccessPanel.h"
 #if (defined (__APPLE__) || defined (_WIN32)) && defined (KIRIN_HYPHA_APP_REF_TRIAL)
  #include "HyphaReferenceAppEntry.h"
 #endif
 #include "HyphaLocalBlindComponent.h"
 #include "HyphaLiveBlindComponent.h"
 #include "HyphaMatchChoicePopup.h"
#endif
