#pragma once

#include <string>
#include <vector>
#include <unordered_map>

namespace Statix {

    // =========================================================================
    // Row — order-preserving map (iterates in CSV insertion order)
    // Replaces std::map<string,string> which sorted keys alphabetically and
    // broke column-position-dependent lookups.
    // =========================================================================
    struct Row
    {
        std::vector<std::string>                     keys;   // insertion order
        std::unordered_map<std::string, std::string> data;

        // Insert or update a value
        std::string& operator[](const std::string& k)
        {
            if (data.find(k) == data.end())
                keys.push_back(k);
            return data[k];
        }

        // Map-compatible lookup (used by rawRow.find("Qualitative1") etc.)
        using MapIter = std::unordered_map<std::string, std::string>::iterator;
        using MapConstIter = std::unordered_map<std::string, std::string>::const_iterator;

        MapIter      find(const std::string& k) { return data.find(k); }
        MapConstIter find(const std::string& k) const { return data.find(k); }
        MapIter      map_end() { return data.end(); }
        MapConstIter map_end()                  const { return data.end(); }

        // size / empty
        size_t size()  const { return data.size(); }
        bool   empty() const { return data.empty(); }

        // ── Range-for support: iterates in insertion order ─────────────────
        struct ConstIter
        {
            const Row* row;
            size_t     idx;

            std::pair<const std::string&, const std::string&>
                operator*() const
            {
                const std::string& k = row->keys[idx];
                return { k, row->data.at(k) };
            }

            ConstIter& operator++() { ++idx; return *this; }
            bool operator!=(const ConstIter& o)    const { return idx != o.idx; }
        };

        ConstIter begin() const { return { this, 0 }; }
        ConstIter end()   const { return { this, keys.size() }; }
    };

    // Table = vector of Rows (row[0] is the sentinel header row)
    using Table = std::vector<Row>;

    // =========================================================================
    // FileImporter
    // =========================================================================
    class FileImporter
    {
    public:
        static bool LoadFile(const std::string& path,
            Table& out,
            std::string& outError);

        static bool LoadCSV(const std::string& path,
            Table& out,
            std::string& outError);

        static bool LoadXLSX(const std::string& path,
            Table& out,
            std::string& outError);

        static std::vector<std::string> TokeniseCSVLine(const std::string& line);
    };

} // namespace Statix