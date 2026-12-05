//------------------------------------------------------------------------
// VocalProcessor - the editor: the black panel
//------------------------------------------------------------------------

#include "VocalProcessorEditor.h"
#include "VocalProcessorController.h"
#include "VocalProcessorDsp.h"
#include "VocalProcessorLayout.h"
#include "VocalProcessorPanelViews.h"
#include "VocalProcessorPresets.h"

#include "pluginterfaces/base/ustring.h"

#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <string>
#include <sys/stat.h>

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

using namespace Steinberg;
using namespace Steinberg::Vst;
using namespace VSTGUI;

namespace VocalProcessor {

namespace {

constexpr uint32_t kTimerMs = 60;

/** The response screen is drawn at a nominal rate: the controller is not
    told the host's, and below 20 kHz the picture barely differs. */
constexpr double kDisplayRate = 48000.0;

CRect toCRect (const Layout::Rect& r)
{
	return CRect (r.left, r.top, r.right, r.bottom);
}

bool isFolder (const std::string& path)
{
#if defined(_WIN32)
	int n = MultiByteToWideChar (CP_UTF8, 0, path.c_str (), -1, nullptr, 0);
	std::wstring w (n > 0 ? n : 1, L'\0');
	MultiByteToWideChar (CP_UTF8, 0, path.c_str (), -1, &w[0], n);
	DWORD a = GetFileAttributesW (w.c_str ());
	return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
#else
	struct stat st;
	return stat (path.c_str (), &st) == 0 && S_ISDIR (st.st_mode);
#endif
}

/** The bundled IRs: <bundle>.vst3/Contents/Resources/Speaker IRs, found from
    this module's own file - .../Contents/MacOS/VocalProcessor on a Mac
    (inside the .component's embedded plugin.vst3 for the AU), and
    ...\Contents\x86_64-win\VocalProcessor.vst3 on Windows. Empty if it
    isn't there. */
std::string irFolder ()
{
	std::string module;
#if defined(_WIN32)
	HMODULE handle = nullptr;
	if (GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
	                        reinterpret_cast<LPCWSTR> (&irFolder), &handle))
	{
		wchar_t buffer[32768];
		DWORD length = GetModuleFileNameW (handle, buffer, 32768);
		if (length > 0 && length < 32768)
		{
			int n = WideCharToMultiByte (CP_UTF8, 0, buffer, static_cast<int> (length), nullptr, 0, nullptr, nullptr);
			module.resize (n > 0 ? n : 0);
			if (n > 0)
				WideCharToMultiByte (CP_UTF8, 0, buffer, static_cast<int> (length), &module[0], n, nullptr, nullptr);
		}
	}
	const char separators[] = "\\/";
	const char* sep = "\\";
#else
	Dl_info info;
	if (dladdr (reinterpret_cast<const void*> (&irFolder), &info) && info.dli_fname)
		module = info.dli_fname;
	const char separators[] = "/";
	const char* sep = "/";
#endif
	// Up two: the file, then MacOS / x86_64-win. That leaves .../Contents.
	for (int i = 0; i < 2 && ! module.empty (); ++i)
	{
		auto cut = module.find_last_of (separators);
		module = cut == std::string::npos ? std::string () : module.substr (0, cut);
	}
	if (module.empty ())
		return {};
	std::string folder = module + sep + "Resources" + sep + "Speaker IRs";
	return isFolder (folder) ? folder : std::string ();
}

/** Where the LOAD dialog opens: the folder the last IR came from, while the
    host runs, else the bundled IRs. */
std::string gLastIrFolder;

} // namespace

//------------------------------------------------------------------------
Editor::Editor (Controller* controller)
: VSTGUIEditor (controller)
, mController (controller)
{
	ViewRect r (0, 0, Layout::kEditorWidth, Layout::kEditorHeight);
	setRect (r);
	for (double& v : mShown)
		v = -1.0;
}

//------------------------------------------------------------------------
bool PLUGIN_API Editor::open (void* parent, const PlatformType& platformType)
{
	if (frame != nullptr)
		return false;
	buildViews (new CFrame (CRect (0, 0, Layout::kEditorWidth, Layout::kEditorHeight), this));
	mTimer = makeOwned<CVSTGUITimer> ([this] (CVSTGUITimer*) { refresh (); }, kTimerMs, true);
	frame->open (parent, platformType);
	return true;
}

//------------------------------------------------------------------------
void PLUGIN_API Editor::close ()
{
	mTimer = nullptr;
	mControls.clear ();
	mScope = nullptr;
	mPreset = nullptr;
	mIrPanel = nullptr;
	mIrRevision = -1;
	mResponseValid = false;
	if (frame != nullptr)
	{
		frame->forget ();
		frame = nullptr;
	}
}

//------------------------------------------------------------------------
void Editor::buildViews (CFrame* target)
{
	using namespace Layout;
	frame = target;
	frame->setBackgroundColor (Panel::Palette::kGround);
	frame->addView (new Panel::Backdrop (CRect (0, 0, kEditorWidth, kEditorHeight)));

	// The preset selector in the header.
	{
		mPreset = new Panel::PresetDisplay (toCRect (presetRect ()), this, static_cast<int32_t> (kProgram));
		std::vector<std::string> names;
		for (int i = 0; i < factoryPresetCount (); ++i)
			names.push_back (factoryPresetName (i));
		mPreset->setNames (names);
		mControls.push_back (mPreset);
		frame->addView (mPreset);
	}

	// The response screen.
	{
		mScope = new Panel::Scope (toCRect (responseScreen ()));
		mScope->setCaption ("RESPONSE AT THE KNOBS");
		mScope->setLegend ("20 HZ", "20 KHZ");
		mScope->setReference ((0.0 - kResponseBottomDb) / (kResponseTopDb - kResponseBottomDb));
		frame->addView (mScope);
	}

	// The speaker IR's screen and LOAD button.
	{
		mIrPanel = new Panel::IrPanel (toCRect (irPanel ()));
		mIrPanel->setOnLoad ([this] () { chooseIr (); });
		frame->addView (mIrPanel);
	}

	Controller* controller = mController;
	for (const Control& c : kControls)
	{
		const CRect r = toCRect (controlRect (c));
		const int32_t tag = static_cast<int32_t> (c.id);
		CControl* control = nullptr;
		if (c.kind == Kind::Knob)
		{
			auto* knob = new Panel::Knob (r, this, tag, kKnobDiameter, c.bipolar);
			knob->setLabel (c.label);
			const ParamID id = c.id;
			// The reading is the host's own text for the value, from the
			// same table - the panel and the host cannot disagree.
			knob->setFormatter ([controller, id] (float value) {
				String128 text {};
				controller->getParamStringByValue (id, value, text);
				char ascii[128];
				UString (text, 128).toAscii (ascii, sizeof ascii);
				return std::string (ascii);
			});
			knob->setDefaultValue (static_cast<float> (paramDef (c.id).defaultNormalized ()));
			control = knob;
		}
		else
		{
			CRect wide (r);
			wide.left -= Panel::RotarySwitch::kOverhang;
			wide.right += Panel::RotarySwitch::kOverhang;
			auto* sw = new Panel::RotarySwitch (wide, this, tag, c);
			std::vector<std::string> names;
			for (int i = 0; i < positionsOf (c); ++i)
				names.push_back (c.names ? c.names[i] : paramDef (c.id).names[i]);
			sw->setNames (names);
			sw->setLabel (c.label);
			control = sw;
		}
		mControls.push_back (control);
		frame->addView (control);
	}

	refresh ();
}

//------------------------------------------------------------------------
void Editor::updateResponse ()
{
	using namespace Layout;
	if (mScope == nullptr || mController == nullptr)
		return;

	double internal[kNumParams];
	for (ParamID id = 0; id < kNumParams; ++id)
		internal[id] = kParams[id].toInternal (mController->getParamNormalized (id));

	double freqs[kResponsePoints], db[kResponsePoints];
	for (int i = 0; i < kResponsePoints; ++i)
		freqs[i] = kResponseMinHz * std::pow (kResponseMaxHz / kResponseMinHz, static_cast<double> (i) / (kResponsePoints - 1));
	if (mController->irSource ().empty ())
		mIrResponse.clear ();
	else if (mIrResponse.size () != static_cast<std::size_t> (kResponsePoints))
	{
		mIrResponse.resize (static_cast<std::size_t> (kResponsePoints));
		irResponse (mController->irSource (), freqs, kResponsePoints, mIrResponse.data ());
	}
	chainResponse (internal, kDisplayRate, freqs, kResponsePoints, db, mIrResponse.empty () ? nullptr : mIrResponse.data ());

	std::vector<float> curve (kResponsePoints);
	double peak = -1000.0;
	double peakHz = 1000.0;
	for (int i = 0; i < kResponsePoints; ++i)
	{
		curve[static_cast<size_t> (i)] = static_cast<float> ((db[i] - kResponseBottomDb) / (kResponseTopDb - kResponseBottomDb));
		if (db[i] > peak)
		{
			peak = db[i];
			peakHz = freqs[i];
		}
	}
	mScope->setCurve (curve);

	char text[64];
	if (peakHz >= 1000.0)
		std::snprintf (text, sizeof text, "PEAK %+.1f DB AT %.1f KHZ", peak, peakHz / 1000.0);
	else
		std::snprintf (text, sizeof text, "PEAK %+.1f DB AT %.0f HZ", peak, peakHz);
	mScope->setAnnotation (text);
}

//------------------------------------------------------------------------
// Bring every control to the controller's value; redraw the screen when a
// value it depends on moved; mark the preset as edited.
//------------------------------------------------------------------------
void Editor::refresh ()
{
	if (mController == nullptr)
		return;

	// The preset the processor is playing, in case automation moved it
	// without the host telling the controller. The answer lands before a
	// later tick reads the values below.
	mController->requestProgram ();

	for (CControl* control : mControls)
	{
		if (control->isEditing ())
			continue;
		const float v = static_cast<float> (mController->getParamNormalized (static_cast<ParamID> (control->getTag ())));
		if (std::fabs (control->getValueNormalized () - v) > 1e-6f)
		{
			control->setValueNormalized (v);
			control->invalid ();
		}
	}

	bool changed = ! mResponseValid;
	if (mController->irRevision () != mIrRevision)
	{
		mIrRevision = mController->irRevision ();
		mIrResponse.clear ();
		changed = true;
	}
	updateIrPanel ();
	for (ParamID id = 0; id < kNumParams; ++id)
	{
		const double v = mController->getParamNormalized (id);
		if (v != mShown[id])
		{
			mShown[id] = v;
			changed = true;
		}
	}
	if (changed)
	{
		updateResponse ();
		mResponseValid = true;

		if (mPreset != nullptr)
		{
			double preset[kNumParams];
			bool edited = false;
			if (factoryPresetValues (mPreset->currentIndex (), preset))
				for (ParamID id = 0; id < kNumParams && ! edited; ++id)
					edited = std::fabs (preset[id] - mShown[id]) > 1e-4;
			mPreset->setModified (edited);
		}
	}
}

//------------------------------------------------------------------------
// The speaker IR: a file dialog, the file read here on the UI thread, and
// the IR handed to the controller, which sends it to the processor.
//------------------------------------------------------------------------
void Editor::chooseIr ()
{
	if (frame == nullptr)
		return;
	auto* selector = CNewFileSelector::create (frame, CNewFileSelector::kSelectFile);
	if (selector == nullptr)
		return;
	selector->setTitle ("Load a speaker impulse response");
	selector->addFileExtension (CFileExtension ("WAV", "wav"));
	selector->addFileExtension (CFileExtension ("AIFF", "aif"));
	selector->addFileExtension (CFileExtension ("AIFF", "aiff"));
	std::string folder = ! gLastIrFolder.empty () && isFolder (gLastIrFolder) ? gLastIrFolder : irFolder ();
	if (! folder.empty ())
		selector->setInitialDirectory (folder.c_str ());
	// The dialog may outlive this editor (the host can close it while the
	// dialog is up), so the callback holds the controller, not the editor;
	// the editor's timer picks the change up from irRevision().
	Controller* controller = mController;
	controller->addRef ();
	selector->run ([controller] (CNewFileSelector* s) {
		if (s->getNumSelectedFiles () >= 1)
		{
			IrSource ir;
			std::string error;
			const std::string path = s->getSelectedFile (0);
			auto cut = path.find_last_of ("/\\");
			if (cut != std::string::npos)
				gLastIrFolder = path.substr (0, cut);
			if (readIrFile (path, ir, error))
				controller->loadIr (ir);
			else
				controller->setIrError ("CANNOT LOAD: " + error);
		}
		controller->release ();
	});
	selector->forget ();
}

void Editor::updateIrPanel ()
{
	if (mIrPanel == nullptr || mController == nullptr)
		return;
	const bool active = static_cast<int> (kParams[kSpeakerType].toPlain (mController->getParamNormalized (kSpeakerType)) + 0.5) == kSpeakerIr;
	mIrPanel->setActive (active);
	// The modelled speaker's own knobs do nothing while an IR plays.
	for (CControl* control : mControls)
	{
		const ParamID id = static_cast<ParamID> (control->getTag ());
		if (id == kSpeakerSize || id == kSpeakerBox || id == kSpeakerModes)
			if (auto* knob = dynamic_cast<Panel::Knob*> (control))
				knob->setDimmed (active && ! mController->irSource ().empty ());
	}
	const std::string& error = mController->irError ();
	mIrPanel->setName (! error.empty () ? error : irDisplayName (mController->irSource ()));
}

//------------------------------------------------------------------------
void Editor::valueChanged (CControl* control)
{
	if (mController == nullptr || control == nullptr)
		return;
	const ParamID tag = static_cast<ParamID> (control->getTag ());
	const ParamValue value = control->getValueNormalized ();
	mController->setParamNormalized (tag, value);
	mController->performEdit (tag, value);
}

void Editor::controlBeginEdit (CControl* control)
{
	if (mController != nullptr && control != nullptr)
		mController->beginEdit (static_cast<ParamID> (control->getTag ()));
}

void Editor::controlEndEdit (CControl* control)
{
	if (mController != nullptr && control != nullptr)
		mController->endEdit (static_cast<ParamID> (control->getTag ()));
}

//------------------------------------------------------------------------
} // namespace VocalProcessor
