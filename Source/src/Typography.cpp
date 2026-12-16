#include "Typography.h"
#include <array>

namespace pp::ui {
namespace {
#include "LexendData.h"

template <size_t N>
juce::Typeface::Ptr loadFace(const unsigned char (&data)[N]) {
    return juce::Typeface::createSystemTypefaceFor(data, N);
}
}

juce::Font lexend(float height, Weight weight) {
    static const std::array faces {
        loadFace(lexendRegular), loadFace(lexendMedium),
        loadFace(lexendSemiBold), loadFace(lexendBold)
    };
    const auto& face = faces[static_cast<size_t>(weight)];
    jassert(face != nullptr);
    return face ? juce::Font(juce::FontOptions(face).withHeight(height))
                : juce::Font(juce::FontOptions(height));
}
}
