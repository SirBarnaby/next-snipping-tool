#include "recorder/KeepAwake.h"

namespace snip::recorder {

KeepAwake::KeepAwake() noexcept {
    wchar_t reason[] = L"Recording a GIF";  // what Windows tells whoever asks who keeps the PC awake
    REASON_CONTEXT context{};
    context.Version = POWER_REQUEST_CONTEXT_VERSION;
    context.Flags = POWER_REQUEST_CONTEXT_SIMPLE_STRING;
    context.Reason.SimpleReasonString = reason;
    request_.reset(PowerCreateRequest(&context));
    PowerSetRequest(request_.get(), PowerRequestDisplayRequired);
    PowerSetRequest(request_.get(), PowerRequestSystemRequired);
}

KeepAwake::~KeepAwake() {
    PowerClearRequest(request_.get(), PowerRequestSystemRequired);
    PowerClearRequest(request_.get(), PowerRequestDisplayRequired);
}

}  // namespace snip::recorder
