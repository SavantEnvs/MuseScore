// Fuzzes MuseScore's MNX importer (src/importexport/mnx): the bytes are one MNX (JSON) score file, opened
// through NotationMnxReader::read the way upstream's mnx_tests do — mnxdom parses the JSON
// (nlohmann_json), validates it against the embedded MNX schema (json_schema_validator), and MnxImporter
// builds the score — and a score that imports cleanly is then laid out (Score::doLayout on every
// score), as ScoreRW::readScore does after a load.
#include <cstdint>
#include <unistd.h>

#include "fuzz_env.h"

#include "engraving/dom/masterscore.h"
#include "importexport/mnx/internal/notationmnxreader.h"
#include "modularity/ioc.h"

extern "C" int LLVMFuzzerInitialize(int*, char***)
{
    mayhem::initEngraving();
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    mayhem::initEngraving();
    std::string path = mayhem::writeTemp(data, size, ".mnx");
    if (path.empty()) {
        return 0;
    }
    mu::engraving::MasterScore* score = mayhem::newScore();
    mu::iex::mnxio::NotationMnxReader reader(muse::modularity::globalCtx());
    muse::Ret ret = reader.read(score, muse::io::path_t(path));
    unlink(path.c_str());
    if (ret) {
        mayhem::layoutAll(score);
    }
    delete score;
    return 0;
}
