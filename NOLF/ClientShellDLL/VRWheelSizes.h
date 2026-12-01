// VRWheelSizes.h: the weapon wheel's interface models, their bind-pose boxes in model
// units, measured from the game's files by tools/wheel-model-sizes.py. Do not edit.
#pragma once

struct VRWheelSize { const char* szModel; float lo[3], hi[3]; };

static const VRWheelSize kVRWheelSizes[] =
{
	{ "chars\\models\\poodle_action.abc", { -5.650f, -13.560f, -13.998f }, { 5.650f, 17.597f, 13.156f } },
	{ "guns\\models_hh\\ak47_hh.abc", { -1.077f, -8.574f, -16.895f }, { 1.077f, 6.476f, 33.440f } },
	{ "guns\\models_hh\\atomlaser2_hh.abc", { -2.177f, -3.843f, -6.999f }, { 1.562f, 5.704f, 17.381f } },
	{ "guns\\models_hh\\atomlaser_hh.abc", { -2.177f, -3.843f, -6.999f }, { 1.562f, 5.704f, 17.381f } },
	{ "guns\\models_hh\\barret_hh.abc", { -0.626f, -1.803f, -3.094f }, { 0.634f, 1.765f, 3.118f } },
	{ "guns\\models_hh\\briefcase_hh.abc", { -7.791f, -21.701f, -8.703f }, { 2.784f, 2.104f, 19.224f } },
	{ "guns\\models_hh\\bucklezip_hh.abc", { -1.884f, -3.225f, -3.096f }, { 1.543f, 5.206f, 8.482f } },
	{ "guns\\models_hh\\cameradis_hh.abc", { -4.650f, -3.542f, -4.968f }, { 4.627f, 2.674f, 15.106f } },
	{ "guns\\models_hh\\codedec_hh.abc", { -5.395f, -4.105f, -3.161f }, { 9.111f, 16.256f, 2.406f } },
	{ "guns\\models_hh\\coin_hh.abc", { -0.125f, -1.996f, -1.996f }, { 0.125f, 1.996f, 1.996f } },
	{ "guns\\models_hh\\contender_hh.abc", { -1.425f, -5.244f, -3.869f }, { 1.403f, 7.488f, 25.411f } },
	{ "guns\\models_hh\\crossbow_hh.abc", { -18.780f, -5.442f, -18.305f }, { 18.780f, 6.017f, 40.650f } },
	{ "guns\\models_hh\\decay_hh.abc", { -1.213f, -2.688f, -1.213f }, { 1.213f, 8.024f, 1.213f } },
	{ "guns\\models_hh\\delisle_hh.abc", { -1.285f, -7.533f, -18.782f }, { 2.879f, 3.201f, 32.715f } },
	{ "guns\\models_hh\\dragunov_hh.abc", { -1.210f, -3.889f, -16.402f }, { 1.180f, 8.299f, 48.119f } },
	{ "guns\\models_hh\\lasergun_hh.abc", { -1.878f, -4.330f, -3.746f }, { 1.712f, 5.785f, 17.381f } },
	{ "guns\\models_hh\\lighter_hh.abc", { -0.618f, -2.358f, -1.286f }, { 0.618f, 2.358f, 1.466f } },
	{ "guns\\models_hh\\lipstick_hh.abc", { -1.574f, -1.671f, -1.574f }, { 1.574f, 7.484f, 1.574f } },
	{ "guns\\models_hh\\luger_hh.abc", { -0.657f, -5.382f, -4.256f }, { 0.658f, 4.126f, 11.140f } },
	{ "guns\\models_hh\\m79_hh.abc", { -1.598f, -4.737f, -21.364f }, { 1.609f, 4.665f, 28.506f } },
	{ "guns\\models_hh\\perfume_hh.abc", { -3.150f, -2.369f, -5.518f }, { 3.150f, 10.776f, 3.150f } },
	{ "guns\\models_hh\\s&w_hh.abc", { -1.582f, -3.933f, -2.463f }, { 1.646f, 4.126f, 10.217f } },
	{ "guns\\models_hh\\speargun_hh.abc", { -4.303f, -6.672f, -15.290f }, { 4.303f, 7.783f, 50.961f } },
	{ "guns\\models_hh\\sterling_hh.abc", { -14.727f, -5.673f, -11.081f }, { 2.763f, 7.855f, 25.405f } },
	{ "guns\\models_hh\\sunglasses_hh.abc", { -7.034f, -1.983f, -0.858f }, { 0.279f, 0.622f, 6.585f } },
	{ "guns\\models_hh\\walther_hh.abc", { -0.813f, -3.813f, -2.357f }, { 0.813f, 4.210f, 11.406f } },
	{ "guns\\models_hh\\walthersmg_hh.abc", { -1.514f, -10.884f, -4.211f }, { 1.306f, 7.762f, 26.390f } },
	{ "guns\\models_pv\\laser.abc", { -0.084f, -0.195f, -0.241f }, { 0.084f, 0.124f, 0.357f } },
	{ "guns\\models_pv\\scope.abc", { -0.123f, -0.162f, -0.651f }, { 0.098f, 0.123f, 0.612f } },
	{ "guns\\models_pv\\silencer.abc", { -0.102f, -0.101f, -0.520f }, { 0.102f, 0.102f, 0.502f } },
};
