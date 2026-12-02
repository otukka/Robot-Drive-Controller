#include "recording_sink.h"

namespace drive::fakes {

void RecordingSink::send_to(const protocol::Endpoint &to, const std::uint8_t *data,
                            std::size_t size) {
    Sent s;
    s.to = to;
    s.decoded = protocol::decode(data, size, s.msg) == protocol::DecodeStatus::Ok;
    sent.push_back(s);
}

} // namespace drive::fakes
