#pragma once

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace aidiediepaste::core {

struct CtcDecodeResult {
    std::string text;
    float meanScore = 0.0f;
    int tokenCount = 0;
};

// Parses newline-separated UTF-8 character dictionary embedded in ONNX model metadata ("character").
// Preserves exact entry order (including literal space entries) and strips CR ('\r').
[[nodiscard]] std::vector<std::string> parseCharacterDictionary(std::string_view metadataUtf8);

// Pure C++20 CTC greedy decoder for PP-OCRv4 recognition outputs [1, timeSteps, numClasses]:
// - Index 0 is the CTC blank token (resets duplicate tracking so repeated chars decode cleanly).
// - Indices 1..N map to dictionary[0..N-1].
// - Index N + 1 (when numClasses >= N + 2) maps to ASCII space (" ").
// - Handles both post-softmax probabilities [0, 1] and raw logits via log-sum-exp normalization.
// - Suppresses low-confidence garbage below minMeanScore.
[[nodiscard]] CtcDecodeResult decodeCtcGreedy(std::span<const float> outputs,
                                              int timeSteps,
                                              int numClasses,
                                              std::span<const std::string> dictionary,
                                              float minMeanScore = 0.50f);

} // namespace aidiediepaste::core
