// Shared harness environment for the MuseScore engraving fuzzers (Qt-free build).
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace mu::engraving {
class MasterScore;
}

namespace mayhem {
// Registers the configuration, font and renderer services the engraving core resolves through the
// IoC, the way src/engraving/tests/environment.cpp does for the unit tests. Idempotent.
void initEngraving();

// A fresh MasterScore with the base style (compat::ScoreAccess::createMasterScoreWithBaseStyle).
mu::engraving::MasterScore* newScore();

// Lays out every score of the master score (parts included), as ScoreRW::readScore does after a load.
void layoutAll(mu::engraving::MasterScore* score);

// Writes data to a fresh file in $TMPDIR (or /tmp) ending in suffix; returns its path ("" on error).
std::string writeTemp(const uint8_t* data, size_t size, const char* suffix);
}
