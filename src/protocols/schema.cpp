#include "schema.h"
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <bit>
#include <stdexcept>

namespace protocol
{
    Schema schema(const QByteArray& json)
    {
        auto doc = QJsonDocument::fromJson(json);
        auto fields = doc.array();
        if (fields.isEmpty() || fields.size() > 64)
            throw std::invalid_argument("JSON-Array mit 1 bis 64 Feldern erwartet");
        Schema result;
        for (auto item : fields)
        {
            auto obj = item.toObject();
            auto check = [&](bool ok, QString key)
            {
                if (!ok)
                    throw std::invalid_argument(QString("Feld %1 · %2 ungültig").arg(result.size() + 1).arg(key).toStdString());
            };
            for (auto key : obj.keys())
            {
                static const QStringList keys{"name", "type", "offset", "endian", "scale", "bias", "unit", "size", "bit", "width"};
                check(keys.contains(key), key);
            }
            Field f;
            f.name = obj["name"].toString().trimmed();
            f.type = obj["type"].toString();
            f.unit = obj["unit"].toString();
            check(!f.name.isEmpty() && f.name.size() <= 64, "name");
            for (auto& old : result)
                check(old.name != f.name, "name");
            auto integer = [&](QString key, int lo, int hi)
            {
                int n = obj[key].toInt(-1);
                check(n >= lo && n <= hi, key);
                return n;
            };
            f.offset = integer("offset", 0, 1469);
            if (obj.contains("endian"))
            {
                auto endian = obj["endian"].toString();
                check(endian == "little" || endian == "big", "endian");
                f.big = endian == "big";
            }
            if (obj.contains("scale"))
                f.scale = obj["scale"].toDouble(NAN);
            if (obj.contains("bias"))
                f.bias = obj["bias"].toDouble(NAN);
            check(std::isfinite(f.scale) && std::isfinite(f.bias), "scale/bias");
            if (f.type == "string")
                f.size = integer("size", 1, 1470);
            else if (f.type == "bits")
            {
                f.bit = integer("bit", 0, 7);
                f.width = integer("width", 1, 64 - f.bit);
                f.size = (f.bit + f.width + 7) / 8;
            }
            else if (f.type == "bool")
                f.size = 1;
            else if (f.type == "float")
                f.size = 4;
            else if (f.type == "double")
                f.size = 8;
            else
            {
                for (int n : {1, 2, 4, 8})
                {
                    auto name = QString("int%1_t").arg(n * 8);
                    if (f.type == name || f.type == "u" + name)
                        f.size = n;
                }
                check(f.size != 0, "type");
            }
            check(f.offset + f.size <= 1470, "offset + Größe");
            result.push_back(f);
        }
        return result;
    }

    Value Field::read(QByteArrayView bytes) const
    {
        if (offset + size > bytes.size())
            return {};
        bytes = bytes.sliced(offset, size);
        if (type == "string")
            return {QString::fromUtf8(bytes).section(QChar(0), 0, 0)};
        quint64 raw = 0;
        for (int i = 0; i < size; i++)
            raw = (raw << 8) | quint8(bytes[big ? i : size - 1 - i]);
        if (type == "bool")
            return {raw ? "true" : "false", raw ? 1. : 0.};
        if (type == "bits")
            raw = (raw >> bit) & (~quint64(0) >> (64 - width));
        QString exact;
        double n;
        if (type == "float")
            n = std::bit_cast<float>(quint32(raw));
        else if (type == "double")
            n = std::bit_cast<double>(raw);
        else if (type.startsWith("int"))
        {
            quint64 sign = quint64(1) << (size * 8 - 1);
            auto value = std::bit_cast<qint64>((raw ^ sign) - sign);
            exact = QString::number(value);
            n = double(value);
        }
        else
        {
            exact = QString::number(raw);
            n = double(raw);
        }
        n = n * scale + bias;
        if (!std::isfinite(n))
            return {};
        if (exact.isEmpty() || scale != 1 || bias != 0)
            exact = QString::number(n, 'g', 15);
        return {exact, n};
    }
} // namespace protocol
