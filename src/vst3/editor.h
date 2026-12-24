#pragma once

#include "public.sdk/source/vst/vsteditcontroller.h"

#ifdef __APPLE__
#include <vector>
#endif

namespace DwskrtwEQ {
    using namespace Steinberg;
    using namespace Steinberg::Vst;

#ifdef __APPLE__
    class EditorController : public EditController {
    public:
        IPlugView* PLUGIN_API createView(FIDString name) override;
        tresult PLUGIN_API setParamNormalized(ParamID id, ParamValue value) override;
        tresult PLUGIN_API notify(IMessage* message) override;
        void editorAttached(EditorView* editor) override;
        void editorRemoved(EditorView* editor) override;
        double displayRate() const { return rate; }

    private:
        void refresh();
        std::vector<EditorView*> editors;
        double rate = 0;
    };
#else
    using EditorController = EditController;
#endif
} // namespace DwskrtwEQ
