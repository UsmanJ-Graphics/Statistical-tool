#include "FileImporter.h"
#include <fstream>
#include <algorithm>
#include <cctype>
#include <filesystem>

#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#endif

namespace Statix {

    bool FileImporter::LoadFile(const std::string& path,
        Table& out,
        std::string& outError)
    {
        std::filesystem::path p(path);
        if (!std::filesystem::exists(p)) {
            outError = "File does not exist: " + path;
            return false;
        }

        std::string ext = p.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(),
            [](unsigned char c) { return std::tolower(c); });

        if (ext == ".csv")  return LoadCSV(path, out, outError);
        if (ext == ".xlsx") return LoadXLSX(path, out, outError);

        outError = "Unsupported file extension '" + ext + "'. Supported: .csv  .xlsx";
        return false;
    }

    bool FileImporter::LoadCSV(const std::string& path,
        Table& out,
        std::string& outError)
    {
        std::ifstream in(path);
        if (!in) { outError = "Unable to open file: " + path; return false; }

        std::string headerLine;
        if (!std::getline(in, headerLine)) {
            outError = "File is empty: " + path;
            return false;
        }
        if (!headerLine.empty() && headerLine.back() == '\r')
            headerLine.pop_back();

        auto columns = TokeniseCSVLine(headerLine);
        if (columns.empty()) {
            outError = "Could not parse header row.";
            return false;
        }

        // Sentinel header row: key == value so DataManager can discover names
        {
            Row h;
            for (const auto& c : columns) h[c] = c;
            out.emplace_back(std::move(h));
        }

        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) continue;

            auto cells = TokeniseCSVLine(line);
            // Pad short rows so every column gets a value (empty string)
            if (cells.size() < columns.size())
                cells.resize(columns.size());

            Row row;
            for (size_t i = 0; i < columns.size(); ++i)
                row[columns[i]] = cells[i];
            out.emplace_back(std::move(row));
        }

        if (out.size() <= 1) {
            outError = "File contained no data rows.";
            return false;
        }
        return true;
    }

    std::vector<std::string> FileImporter::TokeniseCSVLine(const std::string& line)
    {
        std::vector<std::string> tokens;
        std::string cur;
        bool inQuotes = false;

        for (size_t i = 0; i < line.size(); ++i) {
            char c = line[i];
            if (c == '"') {
                if (inQuotes && i + 1 < line.size() && line[i + 1] == '"')
                {
                    cur.push_back('"'); ++i;
                }
                else
                    inQuotes = !inQuotes;
            }
            else if ((c == ',' || c == '\t') && !inQuotes) {
                tokens.emplace_back(std::move(cur));
                cur.clear();
            }
            else {
                cur.push_back(c);
            }
        }
        tokens.emplace_back(std::move(cur));
        return tokens;
    }

    bool FileImporter::LoadXLSX(const std::string& path,
        Table& out,
        std::string& outError)
    {
        (void)path; (void)out;
        outError =
            "Direct XLSX loading is not yet enabled.\n"
            "Quick fix: File -> Save As -> CSV UTF-8 in Excel, then load the .csv.";
        return false;
    }

} // namespace Statix
