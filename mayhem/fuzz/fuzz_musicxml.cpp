// Fuzzes the MusicXML importer (src/importexport/musicxml/internal/import, pass 1 + pass 2) through
// its buffer entry importMusicXmlfromBuffer, then lays out the imported score.
#include <cstdint>

#include "fuzz_env.h"

#include "engraving/dom/masterscore.h"
#include "importexport/musicxml/internal/import/importmusicxml.h"

extern "C" int LLVMFuzzerInitialize(int*, char***)
{
    mayhem::initEngraving();
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    mayhem::initEngraving();
    mu::engraving::MasterScore* score = mayhem::newScore();
    muse::ByteArray ba(data, size);
    muse::Ret ret = mu::iex::musicxml::importMusicXmlfromBuffer(score, u"input.musicxml", ba, true);
    if (ret) {
        mayhem::layoutAll(score);
    }
    delete score;
    return 0;
}
