// Force-included into upstream's iex_mnx module only (mayhem/fuzz/CMakeLists.txt). The MNX reader and
// exporter call muse::make_ret(Ret::Code, muse::String) (notationmnxreader.cpp, mnxexporter.cpp); in the
// Qt build that resolves through String's implicit QString conversion to ret.h's
// make_ret(Ret::Code, const QString&), which NO_QT_SUPPORT compiles out. This supplies the same overload
// for String (the message as UTF-8), so the module builds Qt-free unchanged.
#pragma once

#include "types/ret.h"
#include "types/string.h"

namespace muse {
inline Ret make_ret(Ret::Code e, const String& text)
{
    return make_ret(e, text.toStdString());
}
}
