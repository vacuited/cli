#include <qguiapplication.h>

#include <memory>

#include "search.hpp"

namespace caelestia::cli::search {

using Qt::StringLiterals::operator""_s;

parser::NodePtr parserNode() {
    return parser::leaf<SearchArgs>({
        .name = u"search"_s,
        .help = u"reverse image search a region or file with Google Lens"_s,
        .options = {
            parser::flag(&SearchArgs::quiet, u'q', u"quiet"_s, u"don't send a notification on error"_s),
        },
        .positionals = {
            parser::positional(&SearchArgs::file, u"FILE"_s, u"existing image file to search"_s),
        },
        .app = [](int& argc, char** argv) -> std::unique_ptr<QCoreApplication> {
            return std::make_unique<QGuiApplication>(argc, argv);
        },
        .run = run,
    });
}

} // namespace caelestia::cli::search
