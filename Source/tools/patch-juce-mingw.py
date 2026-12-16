"""Make JUCE 8.0.8 Windows headers linkable with LLVM-MinGW on Linux."""
import sys
from pathlib import Path

root = Path(sys.argv[1]) / "modules"


def patch(relative_path, original, replacement):
    file = root / relative_path
    source = file.read_text(encoding="utf-8")
    if original not in source:
        raise SystemExit(f"Unexpected JUCE source in {relative_path}. Use the original JUCE 8.0.8 release.")
    file.write_text(source.replace(original, replacement), encoding="utf-8")


target_platform = "juce_core/system/juce_TargetPlatform.h"
patch(target_platform, "  #ifdef _MSC_VER\n    #ifdef _WIN64",
      "  #if defined(_MSC_VER) || defined(__MINGW32__)\n    #ifdef _WIN64")
patch(target_platform,
      '  #ifdef __MINGW32__\n    #error "MinGW is not supported. Please use an alternative compiler."\n  #endif\n',
      "")
patch("juce_core/juce_core.cpp", "<Dbghelp.h>", "<dbghelp.h>")
patch("juce_graphics/native/juce_Direct2DImage_windows.cpp", "D2D1_SATURATION_PROP_SATURATION", "0u")
for suffix, value in {"BeginningOfLine": "1", "EndOfLine": "2", "Unknown": "0"}.items():
    patch("juce_gui_basics/native/accessibility/juce_UIATextProvider_windows.h",
          "CaretPosition_" + suffix, value)
for relative_path in ("juce_graphics/native/juce_DirectX_windows.cpp",
                       "juce_gui_basics/native/juce_Direct2DHwndContext_windows.cpp"):
    patch(relative_path, "__uuidof (device)", "__uuidof (IDXGIDevice)")
patch("juce_gui_basics/native/juce_Direct2DHwndContext_windows.cpp", "__uuidof (surface)", "__uuidof (IDXGISurface)")
