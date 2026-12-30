#include "MdEditSet.h"

#include <algorithm>

namespace xqt::md {

std::string applied(const std::string& text, const EditSet& edits) {
    std::string out;
    size_t from = 0;
    for (const Replacement& e: edits) {
        if (e.at < from || text.compare(std::min(e.at, text.size()), e.removed.size(), e.removed) != 0) {
            continue;
        }
        out.append(text, from, e.at - from);
        out += e.inserted;
        from = e.at + e.removed.size();
    }
    out.append(text, from);
    return out;
}

EditSet inverse(const EditSet& edits) {
    EditSet out;
    size_t added = 0, gone = 0;
    for (const Replacement& e: edits) {
        out.push_back({e.at + added - gone, e.inserted, e.removed});
        added += e.inserted.size();
        gone += e.removed.size();
    }
    return out;
}

EditSet composed(const EditSet& first, const EditSet& second) {
    // Both by their places in the text between them; what touches there becomes one replacement. Its part of that text is
    // known: it is made of what the first inserted and what the second removes.
    const EditSet back = inverse(first);
    EditSet out;
    size_t a = 0, b = 0;
    size_t added = 0, gone = 0;  // by the first, before here
    while (a < back.size() || b < second.size()) {
        const auto startOf = [](const EditSet& s, size_t i) { return i < s.size() ? s[i].at : static_cast<size_t>(-1); };
        const size_t begin = std::min(startOf(back, a), startOf(second, b));
        size_t end = begin;
        const size_t fromA = a, fromB = b;
        for (bool more = true; more;) {
            more = false;
            for (; startOf(back, a) <= end && a < back.size(); ++a, more = true) {
                end = std::max(end, back[a].at + back[a].removed.size());
            }
            for (; startOf(second, b) <= end && b < second.size(); ++b, more = true) {
                end = std::max(end, second[b].at + second[b].removed.size());
            }
        }
        std::string between(end - begin, '\0');
        const auto localOf = [&](const EditSet& s, size_t from, size_t to) {
            EditSet local(s.begin() + static_cast<std::ptrdiff_t>(from), s.begin() + static_cast<std::ptrdiff_t>(to));
            for (Replacement& r: local) {
                r.at -= begin;
                between.replace(r.at, r.removed.size(), r.removed);
            }
            return local;
        };
        const EditSet localA = localOf(back, fromA, a);
        const EditSet localB = localOf(second, fromB, b);
        Replacement one{begin + gone - added, applied(between, localA), applied(between, localB)};
        for (size_t i = fromA; i < a; ++i) {
            added += back[i].removed.size();
            gone += back[i].inserted.size();
        }
        if (one.removed != one.inserted) {
            out.push_back(std::move(one));
        }
    }
    return out;
}

size_t movedBy(const EditSet& edits, size_t place) {
    size_t added = 0, gone = 0;
    for (const Replacement& e: edits) {
        if (place <= e.at) {
            break;
        }
        if (place < e.at + e.removed.size()) {
            return e.at + added - gone + std::min(place - e.at, e.inserted.size());
        }
        added += e.inserted.size();
        gone += e.removed.size();
    }
    return place + added - gone;
}

}  // namespace xqt::md
