#pragma once

namespace drive {

// Release version, for example "0.1.0".
const char *version();

// `git describe --always --dirty` at configure time, or "unknown".
const char *git_describe();

} // namespace drive
