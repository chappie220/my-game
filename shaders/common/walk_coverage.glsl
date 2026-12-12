// In walk views only, the floating-point HDR alpha channel also carries
// the missing fraction of a dithered opaque surface. Ordinary opacity
// stays in [0,1]. Glass still blends using its physical opacity.
const float detailTag = 1.;
const float shellTag = 4.;
bool shellSample(float a) { return a > shellTag-.5; }
