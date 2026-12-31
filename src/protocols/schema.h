#pragma once
#include <QString>
#include <QByteArrayView>
#include <cmath>
#include <vector>

namespace protocol
{
    struct Value
    {
        QString text = "–";
        double number = NAN;
    };

    struct Field
    {
        QString name, type, unit;
        int offset = 0, size = 0, bit = 0, width = 0;
        bool big = false;
        double scale = 1, bias = 0;
        Value read(QByteArrayView bytes) const;
    };

    using Schema = std::vector<Field>;
    Schema schema(const QByteArray& json);
} // namespace protocol
