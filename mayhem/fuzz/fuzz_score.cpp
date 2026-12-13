// Fuzzes MuseScore's native score format: the bytes are one score file, opened the way the app opens
// a .mscx (plain XML) or .mscz (zip container: score XML, style, parts/excerpts, images) — through
// compat::loadMsczOrMscx, which dispatches on the file suffix (SCORE_SUFFIX at compile time) — and
// then laid out (Score::doLayout on the score and every part), like ScoreRW::readScore in the
// engraving unit tests. Reaches MscReader/ZipReader, XmlReader, read114..read500 + compat, the DOM
// and rendering/score layout.
#include <cstdint>
#include <unistd.h>

#include "fuzz_env.h"

#include "engraving/compat/mscxcompat.h"
#include "engraving/dom/masterscore.h"

#ifndef SCORE_SUFFIX
#define SCORE_SUFFIX ".mscx"
#endif

extern "C" int LLVMFuzzerInitialize(int*, char***)
{
    mayhem::initEngraving();
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    mayhem::initEngraving();
    std::string path = mayhem::writeTemp(data, size, SCORE_SUFFIX);
    if (path.empty()) {
        return 0;
    }
    mu::engraving::MasterScore* score = mayhem::newScore();
    muse::Ret ret = mu::engraving::compat::loadMsczOrMscx(score, muse::io::path_t(path), true);
    unlink(path.c_str());
    if (ret) {
        mayhem::layoutAll(score);
    }
    delete score;
    return 0;
}
