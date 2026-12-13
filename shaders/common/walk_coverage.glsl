// In walk views the floating-point HDR alpha also encodes coverage.
// Fully opaque geometry uses a value exactly representable in RGBA16F.
// A clear pane over solid geometry then blends to a value between 1 and
// detailTag, distinguishable from both a solid foreground and glass on sky.
// Glass itself still outputs physical opacity for source-over blending.
const float detailTag = 1.125;
const float shellTag = 4.;
bool shellSample(float a) { return a > shellTag-.5; }
