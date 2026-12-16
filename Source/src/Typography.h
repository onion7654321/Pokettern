#pragma once
#include <juce_graphics/juce_graphics.h>

namespace pp::ui {
enum class Weight { regular, medium, semibold, bold };

juce::Font lexend(float height, Weight weight = Weight::regular);

inline juce::Font font(float height, bool emphasis = false) {
    return lexend(height, emphasis ? Weight::semibold : Weight::regular);
}
}
