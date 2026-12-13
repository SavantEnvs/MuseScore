// Functional oracle for mayhem/test.sh: opens a score through the same entry points as the fuzzers
// (by suffix: .mscx/.mscz native, .xml/.musicxml MusicXML, .mnx/.json MNX, anything else
// Guitar Pro: .gp*/.gtp/.ptb), lays it out
// and prints a summary (parts, staves, measures, chords, notes, pages, systems) that test.sh
// compares against golden files.
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>

#include "fuzz_env.h"

#include "engraving/compat/mscxcompat.h"
#include "engraving/dom/chord.h"
#include "engraving/dom/masterscore.h"
#include "engraving/dom/measure.h"
#include "engraving/dom/page.h"
#include "engraving/dom/segment.h"
#include "engraving/engravingerrors.h"
#include "global/io/buffer.h"
#include "importexport/musicxml/internal/import/importmusicxml.h"
#include "importexport/mnx/internal/notationmnxreader.h"
#include "modularity/ioc.h"

namespace mu::iex::guitarpro {
extern mu::engraving::Err importGTP(mu::engraving::MasterScore*, muse::io::IODevice* io, const muse::modularity::ContextPtr& iocCtx,
                                    bool experimental);
}

using namespace mu::engraving;

static bool endsWith(const std::string& s, const std::string& e)
{
    return s.size() >= e.size() && s.compare(s.size() - e.size(), e.size(), e) == 0;
}

int main(int argc, char** argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: %s <score>\n", argv[0]);
        return 2;
    }
    mayhem::initEngraving();
    std::string path = argv[1];
    std::ifstream in(path, std::ios::binary);
    std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

    MasterScore* score = mayhem::newScore();
    bool ok = false;
    if (endsWith(path, ".mscx") || endsWith(path, ".mscz")) {
        ok = bool(compat::loadMsczOrMscx(score, muse::io::path_t(path), true));
    } else if (endsWith(path, ".xml") || endsWith(path, ".musicxml")) {
        muse::ByteArray ba(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
        ok = bool(mu::iex::musicxml::importMusicXmlfromBuffer(score, u"input.musicxml", ba, true));
    } else if (endsWith(path, ".mnx") || endsWith(path, ".json")) {
        ok = bool(mu::iex::mnxio::NotationMnxReader(muse::modularity::globalCtx()).read(score, muse::io::path_t(path)));
    } else {
        muse::io::Buffer buf(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
        buf.open(muse::io::IODevice::ReadOnly);
        ok = mu::iex::guitarpro::importGTP(score, &buf, muse::modularity::globalCtx(), false) == Err::NoError;
    }
    if (!ok) {
        printf("load failed\n");
        delete score;
        return 1;
    }
    mayhem::layoutAll(score);

    size_t measures = 0, chords = 0, notes = 0, rests = 0;
    for (Measure* m = score->firstMeasure(); m; m = m->nextMeasure()) {
        ++measures;
        for (Segment* s = m->first(SegmentType::ChordRest); s; s = s->next(SegmentType::ChordRest)) {
            for (EngravingItem* e : s->elist()) {
                if (!e) {
                    continue;
                }
                if (e->isChord()) {
                    ++chords;
                    notes += toChord(e)->notes().size();
                } else if (e->isRest()) {
                    ++rests;
                }
            }
        }
    }
    printf("parts %zu\n", score->parts().size());
    printf("staves %zu\n", score->nstaves());
    printf("measures %zu\n", measures);
    printf("chords %zu\n", chords);
    printf("notes %zu\n", notes);
    printf("rests %zu\n", rests);
    printf("excerpts %zu\n", score->excerpts().size());
    printf("pages %zu\n", score->npages());
    printf("systems %zu\n", score->systems().size());
    delete score;
    return 0;
}
