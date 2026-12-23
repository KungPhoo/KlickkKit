#pragma once

#include <initializer_list>
#include <string>
#include <utility>
#include <vector>
#include "image.h"

namespace KK {

// A reusable, owning hierarchy of labelled items. No widget or native
// handles are created; a TreeView or a future menu can consume this data.
struct TreeItem {
    std::string id;
    std::string text;
    Image icon;
    std::vector<TreeItem> children;

    TreeItem(std::string id, std::string text,
             std::vector<TreeItem> children = {})
        : id(std::move(id)), text(std::move(text)),
          children(std::move(children)) {}

    TreeItem(std::string id, std::string text,
             Image icon, std::vector<TreeItem> children = {})
        : id(std::move(id)), text(std::move(text)),
          icon(std::move(icon)), children(std::move(children)) {}

    // Prefer a child list for brace initialization, including empty {}.
    TreeItem(std::string id, std::string text,
             std::initializer_list<TreeItem> children)
        : TreeItem(std::move(id), std::move(text),
                   std::vector<TreeItem>(children)) {}
};

using Tree = std::vector<TreeItem>;

} // namespace KK
