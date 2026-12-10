#pragma once

#include <iosfwd>

namespace nbl {

// Runs the public identity and residual-edit controls on a fixed authored network.
bool write_n03_fixture(std::ostream& out);

} // namespace nbl
