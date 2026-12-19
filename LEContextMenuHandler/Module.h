#pragma once

#include <windows.h>

extern HINSTANCE g_module;

void AddModuleReference() noexcept;
void ReleaseModuleReference() noexcept;
long ModuleReferenceCount() noexcept;
long ServerLockCount() noexcept;
void AddServerLock() noexcept;
void ReleaseServerLock() noexcept;
