#pragma once
using ActorStateLog=void(*)(const char*,...);
void registerActorStates(void* L,ActorStateLog logger);
