// SPDX-License-Identifier: GPL-3.0-or-later
#include "DemolitionHill.h"

#include "Modules/ModuleManager.h"

#include "DHGamepad.h"

DEFINE_LOG_CATEGORY(LogDemolitionHill);

class FDemolitionHillModule : public FDefaultGameModuleImpl
{
public:
	virtual void StartupModule() override { DHGamepad::Register(); }
	virtual void ShutdownModule() override { DHGamepad::Unregister(); }
};
IMPLEMENT_PRIMARY_GAME_MODULE(FDemolitionHillModule, DemolitionHill, "DemolitionHill");
