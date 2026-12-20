#include "core/ocr/CtcDecoder.h"

#include <cmath>
#include <cstddef>
#include <limits>

namespace aidiediepaste::core {

std::vector<std::string> parseCharacterDictionary(std::string_view metadataUtf8) {
    std::vector<std::string> dict;
    std::size_t pos = 0;
    const std::size_t len = metadataUtf8.size();

    while (pos < len) {
        const std::size_t nl = metadataUtf8.find('\n', pos);
        const std::size_t end = (nl == std::string_view::npos) ? len : nl;
        std::string_view entry = metadataUtf8.substr(pos, end - pos);
        if (!entry.empty() && entry.back() == '\r') {
            entry.remove_suffix(1);
        }
        if (!entry.empty()) {
            dict.emplace_back(entry);
        }
        if (nl == std::string_view::npos) {
            break;
        }
        pos = nl + 1;
    }

    return dict;
}

CtcDecodeResult decodeCtcGreedy(std::span<const float> outputs,
                                int timeSteps,
                                int numClasses,
                                std::span<const std::string> dictionary,
                                float minMeanScore) {
    CtcDecodeResult result;
    if (timeSteps <= 0 || numClasses <= 1) {
        return result;
    }

    const std::size_t expectedSize =
        static_cast<std::size_t>(timeSteps) * static_cast<std::size_t>(numClasses);
    if (outputs.size() < expectedSize) {
        return result;
    }

    const std::size_t dictSize = dictionary.size();
    const bool hasTrailingSpaceClass =
        static_cast<std::size_t>(numClasses) >= dictSize + 2;

    int prevIndex = -1;
    double scoreSum = 0.0;
    int tokenCount = 0;

    for (int t = 0; t < timeSteps; ++t) {
        const std::size_t rowOffset =
            static_cast<std::size_t>(t) * static_cast<std::size_t>(numClasses);

        int bestIdx = 0;
        float bestVal = outputs[rowOffset];
        float minVal = bestVal;

        for (int c = 1; c < numClasses; ++c) {
            const float v = outputs[rowOffset + static_cast<std::size_t>(c)];
            if (v > bestVal) {
                bestVal = v;
                bestIdx = c;
            }
            if (v < minVal) {
                minVal = v;
            }
        }

        if (bestIdx != 0 && bestIdx != prevIndex) {
            const std::size_t idx = static_cast<std::size_t>(bestIdx);
            const bool mapped =
                (idx >= 1 && idx <= dictSize) || (hasTrailingSpaceClass && idx == dictSize + 1);
            if (mapped) {
                float prob = bestVal;
                // If output looks like raw logits rather than post-softmax probabilities, compute
                // the argmax softmax probability safely using max-shifted exp sum.
                if (bestVal > 1.001f || minVal < -0.001f) {
                    double expSum = 0.0;
                    for (int c = 0; c < numClasses; ++c) {
                        expSum += std::exp(static_cast<double>(
                            outputs[rowOffset + static_cast<std::size_t>(c)] - bestVal));
                    }
                    prob = (expSum > 0.0) ? static_cast<float>(1.0 / expSum) : 0.0f;
                }

                if (idx <= dictSize) {
                    result.text.append(dictionary[idx - 1]);
                } else {
                    result.text.push_back(' ');
                }
                scoreSum += static_cast<double>(prob);
                ++tokenCount;
            }
        }

        prevIndex = bestIdx;
    }

    result.tokenCount = tokenCount;
    if (tokenCount > 0) {
        result.meanScore = static_cast<float>(scoreSum / static_cast<double>(tokenCount));
    }

    if (tokenCount == 0 || result.meanScore < minMeanScore) {
        result.text.clear();
    }

    return result;
}

} // namespace aidiediepaste::core
