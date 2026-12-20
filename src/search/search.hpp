#pragma once

#include <qstring.h>

#include <optional>

#include "parser/node.hpp"

namespace caelestia::cli::search {

struct UploadResult {
    QString imageUrl;
    QString deleteUrl;
};

struct SearchArgs {
    std::optional<QString> file;
    bool quiet = false;
};

[[nodiscard]] QString buildLensUrl(const QString& imageUrl);
[[nodiscard]] UploadResult parseSxcuResponse(const QString& raw, const QString& suffix);
[[nodiscard]] UploadResult parsePomfResponse(const QString& raw);
[[nodiscard]] UploadResult parseLitterboxResponse(const QString& raw);
[[nodiscard]] UploadResult uploadImage(const QString& imagePath);

int run(const SearchArgs& args, const parser::Context& context);
parser::NodePtr parserNode();

} // namespace caelestia::cli::search
