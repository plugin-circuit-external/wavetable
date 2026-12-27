/*
    What this port uses of Gin (https://github.com/FigBug/Gin, modules/gin), in place of the headers of its modules gin, gin_simd,
    gin_dsp, gin_gui, gin_graphics and gin_plugin. The gin_*.{h,cpp} beside this file are Gin's with changes, NOTES.md says which.

    With GIN_HEADLESS (module.wasm) there is no look and feel and no editor. Neither half has Gin's shared memory, semaphores,
    downloads, folder watcher, checks for updates and news, and none of its threads.
*/

#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_core/juce_core.h>
#include <juce_data_structures/juce_data_structures.h>
#include <juce_dsp/juce_dsp.h>
#include <juce_events/juce_events.h>

#if ! GIN_HEADLESS
 #include <juce_audio_utils/juce_audio_utils.h>
 #include <juce_gui_basics/juce_gui_basics.h>
 #include <juce_gui_extra/juce_gui_extra.h>
#endif

#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>
#include <numeric>
#include <optional>
#include <random>
#include <set>

#ifndef GIN_HAS_SIMD
 #define GIN_HAS_SIMD 0
#endif
#if GIN_HAS_SIMD
 #include <gin_simd/mipp/mipp.h>
#endif

#include <gin_dsp/3rdparty/AudioFilter/src/AudioFilterTypes.h>
#include <gin_dsp/3rdparty/AudioFilter/src/FilterInstance.h>
#include <gin_dsp/3rdparty/AudioFilter/src/ParametricCreator.h>
#include <gin_dsp/3rdparty/AudioFilter/src/Response.h>

namespace gin
{
#include <gin/utilities/gin_util.h>
#include <gin/utilities/gin_easing.h>
#include <gin/utilities/gin_point.h>
#include <gin/utilities/gin_lagrange.h>
#include "gin_realtimeasyncupdater.h"
#include "gin_riffparser.h"
#include <gin_simd/math/gin_math.h>

#include "gin_scratchbuffer.h"
#include "gin_audioutil.h" // unchanged, but it includes the file above
#include <gin_dsp/dsp/gin_adsr.h>
#include <gin_dsp/dsp/gin_analogadsr.h>
#include <gin_dsp/dsp/gin_audiofifo.h>
#include <gin_dsp/dsp/gin_bandlimitedlookuptable.h>
#include <gin_dsp/dsp/gin_wavetable.h>
#include <gin_dsp/dsp/gin_distortion.h>
#include "gin_delayline.h"
#include <gin_dsp/dsp/gin_easedvaluesmoother.h>
#include <gin_dsp/dsp/gin_fastmath.h>
#include <gin_dsp/dsp/gin_filter.h>
#include "gin_gateeffect.h"
#include <gin_dsp/dsp/gin_lfo.h>
#include <gin_dsp/dsp/gin_valuesmoother.h>
#include <gin_dsp/dsp/gin_modulation.h>
#include <gin_dsp/dsp/gin_noise.h>
#include <gin_dsp/dsp/gin_oscillators.h>
#include <gin_dsp/dsp/gin_platereverb.h>
#include <gin_dsp/dsp/gin_steplfo.h>
#include "gin_stereodelay.h"
#include "gin_synthesiser.h"
#include <gin_dsp/dsp/gin_dcblocker.h>
#include <gin_dsp/dsp/gin_wtoscillators.h>

#include "gin_parameter.h"
#include "gin_program.h"
#include "gin_processor.h"
#include <gin_plugin/plugin/gin_smoothedparameter.h>
#include <gin_plugin/plugin/gin_imodmatrix.h>
#include "gin_modmatrix.h"
#include <gin_plugin/plugin/gin_noteduration.h>

#if ! GIN_HEADLESS
 #include <gin_gui/utilities/gin_asyncutilities.h>
 #include <gin_gui/utilities/gin_coalescedtimer.h>
 #include <gin_gui/images/gin_imageutilities.h>
 #include <gin_gui/components/gin_componentutils.h>
 #include <gin_gui/components/gin_ginlookandfeel.h>
 #include <gin_gui/components/gin_svgbutton.h>
 #include <gin_gui/components/gin_componentgrid.h>
 #include <gin_gui/utilities/gin_componentmap.h>
 #include <gin/utilities/gin_equationparser.h>
 #include <gin/geometry/gin_catenary.h>
 #include <gin/geometry/gin_geometry.h>
 #include <gin_gui/utilities/gin_varianthelpers.h>
 #include "gin_layoutsupport.h"
 #include <gin_dsp/components/gin_triggeredscope.h>
 #include <gin_dsp/components/gin_xyscope.h>
 #include <gin_dsp/components/gin_wavetablecomponent.h>

bool wantsAccessibleKeyboard (juce::Component&);

 #include <gin_plugin/lookandfeel/gin_pluginlookandfeel.h>
 #include <gin_plugin/lookandfeel/gin_copperlookandfeel.h>
 #include <gin_plugin/lookandfeel/gin_images.h>
 #include <gin_plugin/lookandfeel/gin_resources.h>

 #include <gin_plugin/plugin/gin_midilearn.h>

 #include <gin_plugin/components/gin_assets.h>
 #include "gin_pluginalertwindow.h"
 #include <gin_plugin/components/gin_multiparamcomponent.h>
 #include <gin_plugin/components/gin_modulationsourcebutton.h>
 #include <gin_plugin/components/gin_modulationdepthslider.h>
 #include <gin_plugin/components/gin_modulationoverview.h>
 #include <gin_plugin/components/gin_modsrclistbox.h>
 #include <gin_plugin/components/gin_modcurvebutton.h>
 #include "gin_modmatrixbox.h"
 #include <gin_plugin/components/gin_adsrcomponent.h>
 #include <gin_plugin/components/gin_gateeffectcomponent.h>
 #include <gin_plugin/components/gin_lfocomponent.h>
 #include <gin_plugin/components/gin_steplfocomponent.h>
 #include <gin_plugin/components/gin_pluginbutton.h>
 #include <gin_plugin/components/gin_plugincombobox.h>
 #include <gin_plugin/components/gin_pluginslider.h>
 #include <gin_plugin/components/gin_readout.h>
 #include <gin_plugin/components/gin_paramcomponent.h>
 #include <gin_plugin/components/gin_switch.h>
 #include <gin_plugin/components/gin_select.h>
 #include "gin_synthesiserusage.h"
 #include <gin_plugin/components/gin_knob.h>
 #include <gin_plugin/components/gin_modoverlay.h>
 #include <gin_plugin/components/gin_headers.h>
 #include <gin_plugin/components/gin_parambox.h>
 #include <gin_plugin/components/gin_patchbrowser.h>
 #include "gin_plugineditor.h"
 #include <gin_plugin/components/gin_scaledplugineditor.h>
#endif
} // namespace gin
