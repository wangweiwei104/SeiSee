#include "workthread.h"
#include "util2.h"

#include <QTemporaryFile>
#include <algorithm>
#include <array>
#include <cmath>
#include <queue>

namespace {

// A run holds 24 MiB. Only keys and original indices go to scratch
// storage. The source file remains the backing store for the trace samples.
constexpr int RunSize = 512 * 1024;
struct Entry {
    std::array<double, TraceSortKey::MaxKeys> values;
    int trace;
    int run;
};

struct Earlier {
    const QVector<TraceSortKey> &keys;
    bool reverse;
    bool operator()(const Entry &a, const Entry &b) const
    {
        for (int k = 0; k < keys.size(); ++k) {
            if (a.values[k] != b.values[k])
                return keys[k].descending != reverse
                    ? a.values[k] > b.values[k] : a.values[k] < b.values[k];
        }
        // Break ties explicitly, including across run boundaries.
        return reverse ? a.trace > b.trace : a.trace < b.trace;
    }
};

bool readEntry(QTemporaryFile &file, Entry &entry)
{
    return file.read(reinterpret_cast<char *>(&entry), sizeof entry) == sizeof entry;
}

} // namespace

QString SaveAsWorker::copySorted(QIODevice &out)
{
    if (m_keys.isEmpty() || m_keys.size() > TraceSortKey::MaxKeys)
        return tr("Choose one to five trace headers.");
    for (int k = 0; k < m_keys.size(); ++k) {
        const auto &key = m_keys[k];
        auto *h = m_sf->THdef(key.header);
        if (!h || h->frmt < 0 || !h->expr.ExprString().isEmpty() ||
            (h->frmt && (FormatList::index(h->frmt) < 0 || h->pos < 1 ||
                         h->pos > (m_sf->typeIdx() == 3 ? 256 : 240) - h->frmt % 10 + 1)))
            return tr("Invalid trace header in row %1.").arg(k + 1);
        if (key.from > key.to)
            return tr("From exceeds To in row %1.").arg(k + 1);
        for (int j = 0; j < k; ++j)
            if (m_keys[j].header == key.header)
                return tr("Duplicate header: %1").arg(h->name);
    }

    const int count = m_sf->Nt();
    const bool segy = m_sf->typeName() == "SEG-Y";
    const Earlier earlier{m_keys, m_rev};
    std::vector<Entry> entries;
    entries.reserve(qMin(count, RunSize));
    std::vector<std::unique_ptr<QTemporaryFile>> runs;
    std::vector<int> remaining;
    auto spill = [&]() {
        std::sort(entries.begin(), entries.end(), earlier);
        std::unique_ptr<QTemporaryFile> file(new QTemporaryFile(
            QFileInfo(m_outfn).absoluteDir().filePath(".seisee-sort-XXXXXX")));
        const qint64 size = qint64(entries.size()) * sizeof(Entry);
        if (!file->open() ||
            file->write(reinterpret_cast<const char *>(entries.data()), size) != size ||
            !file->flush() || !file->seek(0))
            return tr("Cannot store the sort index: %1").arg(file->errorString());
        remaining.push_back(int(entries.size()));
        runs.push_back(std::move(file));
        entries.clear();
        return QString();
    };

    int matched = 0;
    int last = -1;
    for (int i = 0; i < count && !m_stop; ++i) {
        int progress = int(40LL * i / count);
        if (last != progress) {
            last = progress;
            xpers(progress, tr("Reading headers… %1 of %2 traces matched").arg(matched).arg(i));
        }
        byte *raw = nullptr;
        const int size = m_sf->ReadRawTrace(raw, i, true);
        std::unique_ptr<byte[]> header(raw);
        if (!raw || size < 240)
            return tr("Cannot read header of trace %1.").arg(i + 1);
        if (segy) {
            const int ns = ui2(raw, 115, m_sf->Swap());
            if (ns && ns != m_sf->Ns())
                return tr("Trace %1 has a different sample count. Sorting requires fixed-length traces.").arg(i + 1);
        }

        bool keep = true;
        Entry item{};
        item.trace = i;
        for (int k = 0; k < m_keys.size(); ++k) {
            const auto &key = m_keys.at(k);
            auto *h = m_sf->THdef(key.header);
            // The legacy iFmt reader treats format 18 as a 32-bit float.
            double value;
            if (h->frmt == 18) {
                memcpy(&value, raw + h->pos - 1, sizeof value);
                if (m_sf->Swap())
                    swap8(&value);
            } else {
                value = m_sf->Th(raw, i, key.header);
            }
            if (!std::isfinite(value))
                return tr("Non-finite %1 on trace %2.").arg(h->name).arg(i + 1);
            if (value < key.from || value > key.to) {
                keep = false;
                break;
            }
            item.values[k] = value;
        }
        if (!keep)
            continue;
        if (entries.size() == RunSize) {
            const QString error = spill();
            if (!error.isEmpty())
                return error;
        }
        item.run = int(runs.size());
        entries.push_back(item);
        ++matched;
    }
    if (m_stop)
        return {};
    if (!matched)
        return tr("No traces match all header ranges. Check From and To.");

    xpers(40, tr("Sorting %1 traces…").arg(matched));
    auto output = [&](const Entry &item) {
        int progress = 40 + int(60LL * m_written / matched);
        if (last != progress) {
            last = progress;
            xpers(progress, tr("Writing sorted traces… %1 of %2").arg(m_written).arg(matched));
        }
        return writeTrace(out, item.trace);
    };
    if (runs.empty()) {
        std::sort(entries.begin(), entries.end(), earlier);
        for (const auto &item : entries) {
            if (m_stop)
                break;
            const QString error = output(item);
            if (!error.isEmpty())
                return error;
        }
        return {};
    }

    // Merge directly into the writer, retaining just the next item per run.
    const QString error = spill();
    if (!error.isEmpty())
        return error;
    auto later = [&](const Entry &a, const Entry &b) { return earlier(b, a); };
    std::priority_queue<Entry, std::vector<Entry>, decltype(later)> queue(later);
    Entry item;
    for (auto &run : runs) {
        if (!readEntry(*run, item))
            return tr("Cannot read the sort index.");
        queue.push(item);
    }
    while (!queue.empty() && !m_stop) {
        item = queue.top();
        queue.pop();
        const QString writeError = output(item);
        if (!writeError.isEmpty())
            return writeError;
        auto &file = *runs[item.run];
        if (--remaining[item.run] > 0) {
            if (!readEntry(file, item))
                return tr("Cannot read the sort index.");
            queue.push(item);
        }
    }
    if (!m_stop && m_written != matched)
        return tr("Incomplete sort index.");
    return {};
}
