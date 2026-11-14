#include "dsp/Envelope.h"

// Envelope and ModEnvelope are header-only: they sit on the per-sample voice hot path and are
// meant to inline. This translation unit exists so the header is compiled (and its warnings
// surfaced) as part of racso_dsp.
