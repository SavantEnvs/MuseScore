// Shared harness environment for the MuseScore engraving fuzzers (Qt-free build).
//
// The Qt-free build (tools/check_build_without_qt) compiles the engraving core with
// ENGRAVING_NO_INTERNAL, so nothing registers IEngravingConfiguration / IEngravingFontsProvider /
// IFontProvider (nor the file system and the MusicXML/MNX importer settings). This file registers
// stand-ins for those services:
//   - the configuration returns the defaults of internal/engravingconfiguration.cpp;
//   - the SMuFL fonts are upstream's own EngravingFont (internal/engravingfont.cpp, compiled in
//     unchanged) reading the real Leland/Bravura metadata JSON shipped in fonts/;
//   - glyph outlines are not rasterised (no FreeType/Qt), so IFontProvider returns simple
//     size-proportional metrics instead of zeros, keeping layout geometry non-degenerate.
// Everything else (readers, importers, DOM, layout) is upstream code built with the sanitizers.

#include "fuzz_env.h"

#include <climits>
#include <cstdlib>
#include <string>
#include <unistd.h>

#include <filesystem>
#include <map>
#include <regex>
#include <fstream>
#include <iterator>
#include <cstring>

#include "modularity/ioc.h"
#include "global/io/ifilesystem.h"
#include "importexport/musicxml/imusicxmlconfiguration.h"
#include "importexport/mnx/imnxconfiguration.h"
#include "draw/ifontprovider.h"
#include "draw/types/font.h"

#include "engraving/iengravingconfiguration.h"
#include "engraving/iengravingfontsprovider.h"
#include "engraving/internal/engravingfont.h"
#include "engraving/engravingmodule.h"
#include "engraving/compat/scoreaccess.h"
#include "engraving/dom/masterscore.h"
#include "engraving/dom/mscore.h"
#include "engraving/dom/stafftype.h"
#include "engraving/dom/instrtemplate.h"
#include "engraving/style/defaultstyle.h"
#include "engraving/infrastructure/smufl.h"
#include "global/types/string.h"

using namespace muse;
using namespace muse::draw;
using namespace mu::engraving;

namespace {
std::string g_root;   // repo root inside the image (holds fonts/ and share/)

// Without Qt there are no compiled-in resources, but the engraving core opens some data by its
// resource path (":/fonts/smufl/glyphnames.json", ":/engraving/instruments/...", styles, chord lists).
// Map each resource path to the source file upstream's .qrc files name for it.
std::map<std::string, std::string> g_resources;

void loadResourceMap()
{
    static const std::regex fileRe("<file(?:\\s+alias=\"([^\"]*)\")?\\s*>([^<]+)</file>");
    static const std::regex prefixRe("<qresource(?:\\s+prefix=\"([^\"]*)\")?");
    for (const char* sub : { "/src/engraving", "/src/importexport" }) {
        std::error_code ec;
        for (auto it = std::filesystem::recursive_directory_iterator(g_root + sub, ec);
             it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
            if (ec || it->path().extension() != ".qrc") {
                continue;
            }
            std::ifstream in(it->path());
            std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
            std::string prefix = "/";
            std::smatch pm;
            if (std::regex_search(text, pm, prefixRe) && pm[1].matched) {
                prefix = pm[1].str();
                if (prefix.empty() || prefix.back() != '/') {
                    prefix += '/';
                }
            }
            for (auto m = std::sregex_iterator(text.begin(), text.end(), fileRe); m != std::sregex_iterator(); ++m) {
                std::string file = (*m)[2].str();
                std::string alias = (*m)[1].matched ? (*m)[1].str() : file;
                g_resources[":" + prefix + alias] = (it->path().parent_path() / file).lexically_normal().string();
            }
        }
    }
}

std::string resolveResource(const std::string& path)
{
    if (path.size() > 1 && path[0] == ':') {
        auto it = g_resources.find(path);
        if (it != g_resources.end()) {
            return it->second;
        }
    }
    return path;
}


// Read-only std::filesystem stand-in for io/internal/filesystem.cpp (which needs Qt): enough for
// muse::io::File to read the score/font files. Every write/modify operation is refused.
class FuzzFileSystem : public io::IFileSystem
{
public:
    static Ret no() { return make_ret(Ret::Code::NotSupported); }
    static std::filesystem::path p(const io::path_t& x) { return std::filesystem::path(resolveResource(x.toStdString())); }

    Ret exists(const io::path_t& path) const override
    {
        std::error_code ec;
        return std::filesystem::exists(p(path), ec) ? make_ok() : make_ret(Ret::Code::UnknownError);
    }

    Ret remove(const io::path_t&, bool) override { return no(); }
    Ret clear(const io::path_t&) override { return no(); }
    Ret copy(const io::path_t&, const io::path_t&, bool) override { return no(); }
    Ret move(const io::path_t&, const io::path_t&, bool) override { return no(); }
    Ret makePath(const io::path_t&) const override { return no(); }
    Ret makeLink(const io::path_t&, const io::path_t&) const override { return no(); }
    io::EntryType entryType(const io::path_t& path) const override
    {
        std::error_code ec;
        if (std::filesystem::is_directory(p(path), ec)) {
            return io::EntryType::Dir;
        }
        if (std::filesystem::is_regular_file(p(path), ec)) {
            return io::EntryType::File;
        }
        return io::EntryType::Undefined;
    }

    RetVal<uint64_t> fileSize(const io::path_t& path) const override
    {
        std::error_code ec;
        uint64_t n = std::filesystem::file_size(p(path), ec);
        if (ec) {
            return RetVal<uint64_t>(make_ret(Ret::Code::UnknownError));
        }
        return RetVal<uint64_t>::make_ok(n);
    }

    RetVal<uint64_t> availableSpace(const io::path_t&) const override { return RetVal<uint64_t>(no()); }
    RetVal<io::paths_t> scanFiles(const io::path_t&, const std::vector<std::string>&, io::ScanMode) const override
    {
        return RetVal<io::paths_t>(no());
    }

    void setAttribute(const io::path_t&, Attribute) const override {}
    bool setPermissionsAllowedForAll(const io::path_t&) const override { return false; }
    RetVal<ByteArray> readFile(const io::path_t& filePath) const override
    {
        RetVal<ByteArray> rv;
        rv.ret = readFile(filePath, rv.val);
        return rv;
    }

    Ret readFile(const io::path_t& filePath, ByteArray& data) const override
    {
        std::ifstream in(resolveResource(filePath.toStdString()), std::ios::binary);
        if (!in) {
            return make_ret(Ret::Code::UnknownError);
        }
        std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        data = ByteArray(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
        return make_ok();
    }

    Ret writeFile(const io::path_t&, const ByteArray&) override { return no(); }
    RetVal<io::StreamId> openStream(const io::path_t&, io::OpenMode) override { return RetVal<io::StreamId>(no()); }
    Ret writeToStream(io::StreamId, const ByteArray&, uint64_t) override { return no(); }
    Ret closeStream(io::StreamId) override { return no(); }
    io::path_t temporaryDirectoryPath() const override
    {
        const char* t = getenv("TMPDIR");
        return io::path_t(std::string(t && *t ? t : "/tmp"));
    }

    io::path_t canonicalFilePath(const io::path_t& f) const override
    {
        std::error_code ec;
        auto c = std::filesystem::weakly_canonical(p(f), ec);
        return ec ? f : io::path_t(c.string());
    }

    io::path_t absolutePath(const io::path_t& f) const override
    {
        std::error_code ec;
        return io::path_t(std::filesystem::absolute(p(f), ec).parent_path().string());
    }

    io::path_t absoluteFilePath(const io::path_t& f) const override
    {
        std::error_code ec;
        return io::path_t(std::filesystem::absolute(p(f), ec).string());
    }

    io::path_t cleanPath(const io::path_t& f) const override { return io::path_t(p(f).lexically_normal().string()); }
    bool isSymLink(const io::path_t& f) const override
    {
        std::error_code ec;
        return std::filesystem::is_symlink(p(f), ec);
    }

    io::path_t symLinkTarget(const io::path_t&) const override { return io::path_t(); }
    DateTime birthTime(const io::path_t&) const override { return DateTime(); }
    DateTime lastModified(const io::path_t&) const override { return DateTime(); }
    Ret isWritable(const io::path_t&) const override { return make_ret(Ret::Code::UnknownError); }
};

// MusicXML import settings, with the defaults of internal/musicxmlconfiguration.cpp (Qt settings).
class FuzzMusicXmlConfiguration : public mu::iex::musicxml::IMusicXmlConfiguration
{
public:
    bool importBreaks() const override { return true; }
    void setImportBreaks(bool) override {}
    async::Channel<bool> importBreaksChanged() const override { return m_ch; }
    bool importLayout() const override { return true; }
    void setImportLayout(bool) override {}
    async::Channel<bool> importLayoutChanged() const override { return m_ch; }
    bool exportLayout() const override { return true; }
    void setExportLayout(bool) override {}
    bool exportMu3Compat() const override { return false; }
    void setExportMu3Compat(bool) override {}
    MusicXmlExportBreaksType exportBreaksType() const override { return MusicXmlExportBreaksType::All; }
    void setExportBreaksType(MusicXmlExportBreaksType) override {}
    bool exportInvisibleElements() const override { return false; }
    void setExportInvisibleElements(bool) override {}
    bool needUseDefaultFont() const override { return false; }
    void setNeedUseDefaultFont(bool) override {}
    async::Channel<bool> needUseDefaultFontChanged() const override { return m_ch; }
    void setNeedUseDefaultFontOverride(std::optional<bool>) override {}
    bool needAskAboutApplyingNewStyle() const override { return false; }
    void setNeedAskAboutApplyingNewStyle(bool) override {}
    async::Channel<bool> needAskAboutApplyingNewStyleChanged() const override { return m_ch; }
    bool inferTextType() const override { return false; }
    void setInferTextType(bool) override {}
    async::Channel<bool> inferTextTypeChanged() const override { return m_ch; }
    void setInferTextTypeOverride(std::optional<bool>) override {}

private:
    async::Channel<bool> m_ch;
};

// MNX import/export settings, with the defaults of mnx/internal/mnxconfiguration.cpp (Qt settings).
class FuzzMnxConfiguration : public mu::iex::mnxio::IMnxConfiguration
{
public:
    int mnxIndentSpaces() const override { return 4; }
    void setMnxIndentSpaces(int) override {}
    bool mnxExportBeams() const override { return true; }
    void setMnxExportBeams(bool) override {}
    bool mnxExportRestPositions() const override { return false; }
    void setMnxExportRestPositions(bool) override {}
    bool mnxRequireExactSchemaValidation() const override { return true; }
    void setMnxRequireExactSchemaValidation(bool) override {}
};

class FuzzFontProvider : public IFontProvider
{
public:
    int addSymbolFont(const String&, const io::path_t&) override { return 0; }
    int addSymbolFont(const String&, std::shared_ptr<io::IODevice>) override { return 0; }

    static double sz(const Font& f)
    {
        double p = f.pointSizeF();
        if (p <= 0) {
            p = f.pixelSize() > 0 ? f.pixelSize() : 10.0;
        }
        return p;
    }

    double lineSpacing(const Font& f) const override { return sz(f) * 1.2; }
    double xHeight(const Font& f) const override { return sz(f) * 0.5; }
    double height(const Font& f) const override { return sz(f); }
    double capHeight(const Font& f) const override { return sz(f) * 0.7; }
    double ascent(const Font& f) const override { return sz(f) * 0.8; }
    double descent(const Font& f) const override { return sz(f) * 0.2; }
    double underlinePos(const Font& f) const override { return sz(f) * 0.1; }
    double lineWidth(const Font& f) const override { return sz(f) * 0.05; }
    double strikeOutPos(const Font& f) const override { return sz(f) * 0.3; }
    bool inFont(const Font&, char32_t) const override { return true; }
    double horizontalAdvance(const Font& f, const String& s) const override { return sz(f) * 0.6 * s.size(); }
    double horizontalAdvance(const Font& f, char32_t) const override { return sz(f) * 0.6; }
    RectF boundingRect(const Font& f, const String& s) const override
    {
        return RectF(0, -sz(f) * 0.8, sz(f) * 0.6 * s.size(), sz(f));
    }

    RectF boundingRect(const Font& f, char32_t) const override { return RectF(0, -sz(f) * 0.8, sz(f) * 0.6, sz(f)); }
    RectF tightBoundingRect(const Font& f, const String& s) const override { return boundingRect(f, s); }
};

class FuzzEngravingConfiguration : public IEngravingConfiguration
{
public:
    io::path_t appDataPath() const override { return io::path_t(); }
    io::path_t defaultStyleFilePath() const override { return io::path_t(); }
    void setDefaultStyleFilePath(const io::path_t&) override {}
    async::Channel<io::path_t> defaultStyleFilePathChanged() const override { return m_pathCh; }
    io::path_t partStyleFilePath() const override { return io::path_t(); }
    void setPartStyleFilePath(const io::path_t&) override {}
    async::Channel<io::path_t> partStyleFilePathChanged() const override { return m_pathCh; }
    SizeF defaultPageSize() const override { return SizeF(210, 297); }   // A4 in mm, as upstream's default
    bool canLayoutIcons() const override { return false; }
    String iconsFontFamily() const override { return String(); }
    Color defaultColor() const override { return Color::BLACK; }
    Color displayedDefaultColor(bool) const override { return Color::BLACK; }
    void setDisplayedDefaultColor(Color, bool) override {}
    async::Channel<bool, Color> displayedDefaultColorChanged() const override { return m_boolColorCh; }
    void resetDisplayedDefaultColors() override {}
    Color indicatorIconInvertedSelectionColor() const override { return Color::BLACK; }
    Color lassoColor() const override { return Color::BLACK; }
    Color warningColor() const override { return Color::BLACK; }
    Color warningSelectedColor() const override { return Color::BLACK; }
    Color criticalColor() const override { return Color::BLACK; }
    Color criticalBackgroundColor() const override { return Color::WHITE; }
    Color criticalSelectedColor() const override { return Color::BLACK; }
    Color thumbnailBackgroundColor() const override { return Color::WHITE; }
    Color noteBackgroundColor() const override { return Color::WHITE; }
    Color fontPrimaryColor() const override { return Color::BLACK; }
    Color voiceColor(voice_idx_t) const override { return Color::BLACK; }
    Color selectionColor(voice_idx_t, bool, bool) const override { return Color::BLACK; }
    void setSelectionColor(voice_idx_t, Color) override {}
    async::Channel<voice_idx_t, Color> selectionColorChanged() const override { return m_voiceColorCh; }
    bool dynamicsApplyToAllVoices() const override { return true; }
    void setDynamicsApplyToAllVoices(bool) override {}
    async::Channel<bool> dynamicsApplyToAllVoicesChanged() const override { return m_boolCh; }
    bool autoUpdateFretboardDiagrams() const override { return false; }
    void setAutoUpdateFretboardDiagrams(bool) override {}
    async::Channel<bool> autoUpdateFretboardDiagramsChanged() const override { return m_boolCh; }
    Color formattingColor() const override { return Color::BLACK; }
    async::Channel<Color> formattingColorChanged() const override { return m_colorCh; }
    Color invisibleColor() const override { return Color::BLACK; }
    async::Channel<Color> invisibleColorChanged() const override { return m_colorCh; }
    Color unlinkedColor() const override { return Color::BLACK; }
    async::Channel<Color> unlinkedColorChanged() const override { return m_colorCh; }
    Color frameColor() const override { return Color::BLACK; }
    async::Channel<Color> frameColorChanged() const override { return m_colorCh; }
    Color scoreGreyColor() const override { return Color::BLACK; }
    Color highlightSelectionColor(voice_idx_t) const override { return Color::BLACK; }
    Color highlightCriticalColor() const override { return Color::BLACK; }
    const DebuggingOptions& debuggingOptions() const override { return m_debug; }
    void setDebuggingOptions(const DebuggingOptions&) override {}
    async::Notification debuggingOptionsChanged() const override { return m_notify; }
    // A fuzzed .mscz must not make the harness read files outside the input.
    bool allowReadingImagesFromOutsideMscz() const override { return false; }
    bool guitarProImportExperimental() const override { return false; }
    bool negativeFretsAllowed() const override { return false; }
    void setGuitarProMultivoiceEnabled(bool) override {}
    bool guitarProMultivoiceEnabled() const override { return false; }
    bool minDistanceForPartialSkylineCalculated() const override { return false; }
    bool specificSlursLayoutWorkaround() const override { return false; }
    bool preferSameStringForTranspose() const override { return false; }
    void setPreferSameStringForTranspose(bool) override {}
    bool keepDeadNotesUnchangedOnTranspose() const override { return false; }

private:
    async::Channel<io::path_t> m_pathCh;
    async::Channel<bool, Color> m_boolColorCh;
    async::Channel<voice_idx_t, Color> m_voiceColorCh;
    async::Channel<bool> m_boolCh;
    async::Channel<Color> m_colorCh;
    async::Notification m_notify;
    DebuggingOptions m_debug;
};

// Same lookup rules as internal/engravingfontsprovider.cpp (which needs Qt for one path call).
class FuzzEngravingFontsProvider : public IEngravingFontsProvider
{
public:
    void addInternalFont(const std::string& name, const std::string& family, const io::path_t& filePath) override
    {
        addFont(name, family, filePath, filePath);
    }

    void addFont(const std::string& name, const std::string& family, const io::path_t& file, const io::path_t& metadata)
    {
        m_fonts.push_back(std::make_shared<EngravingFont>(name, family, file, metadata));
    }

    void addExternalFont(const std::string&, const std::string&, const io::path_t&, const io::path_t&) override {}
    void addExternalFont(const std::string&, const std::string&, std::shared_ptr<io::IODevice>,
                         std::shared_ptr<io::IODevice>) override {}

    IEngravingFontPtr fontByName(const std::string& name) const override
    {
        std::shared_ptr<EngravingFont> f = find(name);
        if (!f) {
            f = find(m_fallback);
        }
        f->ensureLoad();
        return f;
    }

    std::vector<IEngravingFontPtr> fonts() const override
    {
        return std::vector<IEngravingFontPtr>(m_fonts.begin(), m_fonts.end());
    }

    void setFallbackFont(const std::string& name) override { m_fallback = name; }
    IEngravingFontPtr fallbackFont() const override { return fontByName(m_fallback); }
    bool isFallbackFont(const IEngravingFont* f) const override { return find(m_fallback).get() == f; }
    void clearExternalFonts() override {}
    void loadAllFonts() override
    {
        for (auto& f : m_fonts) {
            f->ensureLoad();
        }
    }

private:
    std::shared_ptr<EngravingFont> find(const std::string& name) const
    {
        String lo = String::fromStdString(name).toLower();
        for (const auto& f : m_fonts) {
            if (String::fromStdString(f->name()).toLower() == lo) {
                return f;
            }
        }
        return nullptr;
    }

    std::vector<std::shared_ptr<EngravingFont> > m_fonts;
    std::string m_fallback;
};

std::string findRoot()
{
    // The binaries live in <root>/ (e.g. /mayhem/fuzz_mscx); fonts/ is beside them.
    char buf[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    std::string dir = ".";
    if (n > 0) {
        buf[n] = 0;
        dir = buf;
        dir = dir.substr(0, dir.find_last_of('/'));
    }
    for (int up = 0; up < 4; ++up) {
        if (access((dir + "/fonts/leland/leland_metadata.json").c_str(), R_OK) == 0) {
            return dir;
        }
        dir += "/..";
    }
    return "/mayhem";
}
}

namespace mayhem {
void initEngraving()
{
    static bool done = false;
    if (done) {
        return;
    }
    done = true;

    g_root = findRoot();
    loadResourceMap();
    auto ioc = modularity::globalIoc();
    ioc->registerExport<io::IFileSystem>("fuzz", new FuzzFileSystem());
    ioc->registerExport<IFontProvider>("fuzz", new FuzzFontProvider());
    ioc->registerExport<mu::iex::musicxml::IMusicXmlConfiguration>("fuzz", new FuzzMusicXmlConfiguration());
    ioc->registerExport<mu::iex::mnxio::IMnxConfiguration>("fuzz", new FuzzMnxConfiguration());
    ioc->registerExport<IEngravingConfiguration>("fuzz", new FuzzEngravingConfiguration());
    auto fonts = std::make_shared<FuzzEngravingFontsProvider>();
    ioc->registerExport<IEngravingFontsProvider>("fuzz", fonts);

    MScore::testMode = true;
    MScore::noGui = true;

    // EngravingModule registers the renderers and initialises the DOM (drumset, figured bass, ...).
    static EngravingModule module;
    module.registerExports();

    fonts->addFont("Leland", "Leland", g_root + "/fonts/leland/Leland.otf", g_root + "/fonts/leland/leland_metadata.json");
    fonts->addFont("Bravura", "Bravura", g_root + "/fonts/bravura/Bravura.otf", g_root + "/fonts/bravura/Bravura.json");
    fonts->setFallbackFont("Bravura");
    Smufl::init();
    fonts->loadAllFonts();

    DefaultStyle::instance()->init(io::path_t(), io::path_t(), SizeF(210, 297));
    StaffType::initStaffTypes(Color::BLACK);
    module.onInit(IApplication::RunMode::ConsoleApp);
    loadInstrumentTemplates(g_root + "/share/instruments/instruments.xml");
}

MasterScore* newScore()
{
    return compat::ScoreAccess::createMasterScoreWithBaseStyle(nullptr);
}

void layoutAll(MasterScore* score)
{
    for (Score* s : score->scoreList()) {
        s->doLayout();
    }
}

std::string writeTemp(const uint8_t* data, size_t size, const char* suffix)
{
    const char* tmp = getenv("TMPDIR");
    std::string path = std::string(tmp && *tmp ? tmp : "/tmp") + "/msfuzz-XXXXXX" + suffix;
    int fd = mkstemps(path.data(), (int)strlen(suffix));
    if (fd < 0) {
        return std::string();
    }
    size_t off = 0;
    while (off < size) {
        ssize_t w = ::write(fd, data + off, size - off);
        if (w <= 0) {
            close(fd);
            unlink(path.c_str());
            return std::string();
        }
        off += (size_t)w;
    }
    close(fd);
    return path;
}
}
