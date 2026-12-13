// Fuzzes the Guitar Pro family importer (src/importexport/guitarpro): importGTP dispatches on the
// file's magic bytes to GP3/GP4/GP5 binary readers, the GP6 .gpx BCFZ/BCFS container, GP7/8 .gp
// zip+XML, or PowerTab .ptb. A score that imports cleanly is then laid out (tab staves, bends,
// grace notes), as the app does on open. Layout is skipped after a failed import, as upstream's
// guitarpro tests do (a failed import may leave a score layout rejects).
#include <cstdint>

#include "fuzz_env.h"

#include "engraving/dom/masterscore.h"
#include "engraving/engravingerrors.h"
#include "global/io/buffer.h"
#include "modularity/ioc.h"

namespace mu::iex::guitarpro {
extern mu::engraving::Err importGTP(mu::engraving::MasterScore*, muse::io::IODevice* io, const muse::modularity::ContextPtr& iocCtx,
                                    bool experimental);
}

extern "C" int LLVMFuzzerInitialize(int*, char***)
{
    mayhem::initEngraving();
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    mayhem::initEngraving();
    mu::engraving::MasterScore* score = mayhem::newScore();
    muse::io::Buffer buf(data, size);
    buf.open(muse::io::IODevice::ReadOnly);
    mu::engraving::Err err = mu::iex::guitarpro::importGTP(score, &buf, muse::modularity::globalCtx(), false);
    if (err == mu::engraving::Err::NoError) {
        mayhem::layoutAll(score);
    }
    delete score;
    return 0;
}
