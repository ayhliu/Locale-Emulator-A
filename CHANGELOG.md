# Changelog

A chronological record of changes made to Locale-Emulator-A.

## 2026-12-16

**Commit:** `refactor: [C++] replace C# context-menu handler with native COM server`

**Problem**

Every right-click on a Windows Explorer file permanently leaked four GDI objects.

**Context**

The previous C# in-process COM shell extension created four caller-owned HBITMAP handles per handler instance using `Bitmap.GetHbitmap()`. COM releasing the .NET wrapper does not immediately trigger its managed finalizer due to nondeterministic garbage collection. Additionally, the finalizer deleted only two of the four handles.

**Implementation**

Replaced the C# handler with `LEContextMenuHandlerNative.dll`, a native C++ COM server implementing `IClassFactory`, `IShellExtInit`, and `IContextMenu`.


**Validation**

Repeated right-click testing confirmed that explorer.exe's GDI objects count no longer increases linearly.

## Acknowledgements

GPT-5.6 Sol.
