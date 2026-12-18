// In walk views the floating-point HDR alpha also encodes coverage.
// A clear pane over a solid detail blends to a value between 1 and
// detailTag. Glass itself still outputs opacity for source-over blending.
const float detailTag = 1.125;
const float shellTag = 4.;
bool shellSample(float a) { return a > shellTag-.5 && a <= shellTag+1.; }
bool transitionSample(float a) { return a > 0. && a != detailTag && a <= shellTag+1.; }

// RGBA32F preserves the skin mask in [512,576]. Even the clearest glass
// (.177 opacity) drops the tag below 512. Two .89-opacity panes still
// leave it above the transition range, so glazed skin resolves as solid.
// 480 remains distinct from the skin interval even behind a .177 pane.
const float strandTag = 480.;
const float skinTag = 512.;
const float maskRange = 64.;
float encodeSkin(float mask) { return skinTag + maskRange*mask; }
bool skinSample(float a) { return a >= skinTag && a <= skinTag+maskRange; }
float skinWeight(float a) { return (a-skinTag)/maskRange; }
