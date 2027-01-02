module;
#include <QByteArray>
#include <QMap>
#include <QSet>
#include <QUuid>
#include <linux/input-event-codes.h>
#include <protozero/pbf_reader.hpp>
#include <protozero/pbf_writer.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

module crosspoint.ledwire;
import crosspoint.scriptkeys;
import crosspoint.effects;

namespace crosspoint::led
{
namespace
{
using Reader = protozero::pbf_reader;
using Wire = protozero::pbf_wire_type;
using Data = protozero::data_view;
using Colors = QMap<int, QByteArray>;
constexpr auto prefix = "type.googleapis.com/logi.protocol.";
constexpr auto details = "integrations.InstanceInfo";
constexpr auto identity = "integrations.IntegrationID";
enum Verb { Get = 1, Set = 2, Subscribe = 5 };

struct Invalid {};
void require(bool ok)
{
    if (!ok)
        throw Invalid{};
}

// A small, fixed schema. Reject duplicate singular fields and wrong wire
// types before calling protozero's typed accessors, including in debug builds.
struct Fields {
    std::array<Data, 9> bytes{};
    std::array<uint32_t, 9> number{};
    std::vector<Data> repeated;

    Fields(Data data, unsigned numbers, unsigned blobs, unsigned list = 0)
    {
        Reader reader{data};
        while (reader.next()) {
            const auto tag = reader.tag();
            require(tag < bytes.size());
            const unsigned bit = 1u << tag;
            if (numbers & bit) {
                require(reader.wire_type() == Wire::varint);
                number[tag] = reader.get_uint32();
                numbers ^= bit;
            } else {
                require(reader.wire_type() == Wire::length_delimited);
                if (tag == list) {
                    require(repeated.size() < 512);
                    repeated.push_back(reader.get_view());
                } else {
                    require(blobs & bit);
                    bytes[tag] = reader.get_view();
                    blobs ^= bit;
                }
            }
        }
    }

    QByteArray text(int tag) const { return {bytes[tag].data(), qsizetype(bytes[tag].size())}; }
};

constexpr unsigned field(unsigned n) { return 1u << n; }

QByteArray rgb(Data source)
{
    const Fields color(source, 0, field(1));
    require(color.bytes[1].data());
    Reader reader{color.bytes[1]};
    QByteArray result(3, 0);
    unsigned seen = 0;
    while (reader.next()) {
        const auto tag = reader.tag();
        require(tag >= 1 && tag <= 4 && !(seen & field(tag)) && reader.wire_type() == Wire::fixed32);
        seen |= field(tag);
        const float value = reader.get_float();
        require(value >= 0 && value <= 1);
        if (tag < 4)
            result[tag - 1] = char(std::lround(value * 255));
    }
    return result;
}

// Both target lists and bitmap words arrive as packed protobuf uint32.
template<typename F>
int packed(Data bytes, int limit, F visit)
{
    const char *cursor = bytes.data();
    require(cursor != nullptr);
    const auto end = cursor + bytes.size();
    int count = 0;
    while (cursor < end) {
        require(count < limit);
        const auto value = protozero::decode_varint(&cursor, end);
        require(value <= UINT32_MAX);
        visit(count++, uint32_t(value));
    }
    return count;
}

bool perKey(Data targets)
{
    bool found = false;
    packed(targets, 8, [&](int, uint32_t type) { found |= type == 3; });
    return found;
}

bool present(int input)
{
    if (input == game::SdkLights::internationalBackslash)
        return true;
    // Script output can address more keys than this board has lamps.
    // Unmapped commands must not displace a running profile effect.
    static const QSet<int> inputs = [] {
        QSet<int> result;
        for (const auto &key : keyboard())
            result.insert(key.input);
        return result;
    }();
    return inputs.contains(input);
}

int sdkInput(int usage)
{
    return usage == 50 ? game::SdkLights::internationalBackslash : scripts::hidInput(usage);
}

template<typename F>
void keys(Data data, F visit)
{
    const Fields group(data, field(1), 0, 2);
    const auto kind = group.number[1];
    require(kind >= 1 && kind <= 4);
    for (const auto item : group.repeated) {
        const Fields key(item, field(2), field(1));
        const auto code = key.number[2];
        if (code > 0xffff)
            continue;
        // The LED SDK spells Pause as 0x145. The Lua guide uses 0x146.
        const int input = kind == 1 ? sdkInput(code) :
                          kind == 2 ? (code == 0x145 ? KEY_PAUSE : scripts::scanInput(code)) : 0;
        if (present(input))
            visit(input, key.bytes[1]);
        if (kind == 2 && input == KEY_BACKSLASH)
            visit(game::SdkLights::internationalBackslash, key.bytes[1]);
    }
}

void bitmap(Data source, Colors &layer)
{
    const Fields image(source, 0, field(2) | field(3));
    QSet<int> exclude;
    if (image.bytes[3].size())
        keys(image.bytes[3], [&](int input, Data) { exclude.insert(input); });

    // The 21 by 6 raster uses only the keyboard usage page. In particular
    // 226 is Left Alt here, even though consumer usage 226 means Mute.
    static constexpr uint8_t layout[6][21] = {
        {41,58,59,60,61,62,63,64,65,66,67,68,69,70,71,72},
        {53,30,31,32,33,34,35,36,37,38,39,45,46,42,73,74,75,83,84,85,86},
        {43,20,26,8,21,23,28,24,12,18,19,47,48,49,76,77,78,95,96,97,87},
        {57,4,22,7,9,10,11,13,14,15,51,52,50,40,0,0,0,92,93,94},
        {225,0,29,27,6,25,5,17,16,54,55,56,0,229,0,82,0,89,90,91,88},
        {224,227,226,0,0,44,0,0,0,0,0,230,231,101,228,80,81,79,98,99}
    };
    const int count = packed(image.bytes[2], 126, [&](int index, uint32_t word) {
        // The SDK sends B,G,R,A from high byte to low. Zero alpha skips
        // this key, preserving either its last override or the profile.
        if (!(word & 0xff))
            return;
        const int input = sdkInput(layout[index / 21][index % 21]);
        if (present(input) && !exclude.contains(input)) {
            const char bytes[]{char(word >> 8), char(word >> 16), char(word >> 24)};
            layer.insert(input, QByteArray(bytes, 3));
        }
    });
    require(count == 126);
}

void update(Data item, Colors &layer, Colors &saved)
{
    const Fields operation(item, field(1), field(2) | field(3) | field(4) | field(5) |
                                          field(6) | field(7) | field(8));
    require(operation.number[1] == Set);
    int command = 0;
    for (int i = 2; i <= 8; ++i) {
        if (operation.bytes[i].data()) {
            require(command == 0);
            command = i;
        }
    }
    require(command != 0);
    const Data value = operation.bytes[command];
    if (command == 2 || command == 3) {
        const Fields state(value, field(1), field(2));
        const bool save = state.number[1] == 1;
        require(save || state.number[1] == 2);
        auto &dest = save ? saved : layer;
        const auto &src = save ? layer : saved;
        if (command == 2) {
            if (perKey(state.bytes[2]))
                dest = src;
        } else {
            keys(state.bytes[2], [&](int input, Data) {
                if (src.contains(input))
                    dest.insert(input, src.value(input));
                else
                    dest.remove(input);
            });
        }
    } else if (command == 4) {
        const Fields global(value, 0, field(1) | field(2));
        if (perKey(global.bytes[1])) {
            const auto color = rgb(global.bytes[2]);
            layer.clear();
            for (const auto &key : keyboard())
                layer.insert(key.input, color);
            layer.insert(game::SdkLights::internationalBackslash, color);
            // Keep the global color with the layer so whole-device save
            // and restore include it and individual key updates leave it alone.
            layer.insert(game::SdkLights::global, color);
        }
    } else if (command == 6) {
        bitmap(value, layer);
    } else if (command == 7) {
        keys(value, [&](int input, Data color) { layer.insert(input, rgb(color)); });
    }
    // Zone-only devices and SDK configuration have no keyboard output.
}

std::string payload(const char *type, const std::string &data)
{
    std::string any;
    protozero::pbf_writer writer(any);
    writer.add_string(1, std::string(prefix) + type);
    writer.add_bytes(2, data);
    return any;
}

std::string id(const QByteArray &integration, const QByteArray &instance = {})
{
    std::string data;
    protozero::pbf_writer writer(data);
    writer.add_string(1, integration.toStdString());
    if (!instance.isEmpty()) {
        writer.add_string(3, instance.toStdString());
        writer.add_uint32(4, 1);
    }
    return payload(instance.isEmpty() ? identity : details, data);
}

QByteArray token()
{
    return QUuid::createUuid().toByteArray(QUuid::Id128).left(16);
}
} // namespace

QByteArray Client::receive(const QByteArray &message, bool focused, const QByteArray &resume)
{
    try {
        require(!message.isEmpty() && message.size() <= 65536);
        const Fields envelope({message.constData(), size_t(message.size())}, field(2),
                              field(1) | field(3) | field(4) | field(6));
        const auto path = envelope.text(3);
        const auto verb = envelope.number[2];
        require(envelope.bytes[1].size() <= 128 && path.startsWith("/api/v1/"));
        const Fields any(envelope.bytes[6], 0, field(1) | field(2));
        const auto type = any.text(1);
        const auto data = any.bytes[2];
        const auto is = [&](const char *name) { return type == QByteArray(prefix) + name; };
        const auto check = [&](Data info) {
            const Fields client(info, field(4), field(1) | field(2) | field(3));
            require(client.number[4] == 1);
            if (!registered && !resume.isEmpty()) {
                // The Windows runtime reconnects with a batch, without a
                // second register or activate. Only accept our last instance.
                require(client.bytes[3].size() == 16 && client.text(3) + client.text(1) == resume);
                integration = client.text(1);
                instance = client.text(3);
                registered = true;
            }
            require(active() && client.text(1) == integration && client.text(3) == instance);
        };
        std::string answer;
        if (verb == Set && path == "/api/v1/integration/register") {
            require(!registered && is("integrations.SDKIntegration"));
            const Fields client(data, 0, field(1) | field(3));
            // The executable path is untrusted. Never use it to grant access.
            require(client.bytes[1].size() > 0);
            answer = id(token());
            registered = true;
        } else if (verb == Set && path == "/api/v1/integration/activate") {
            require(registered && !active() && is(details));
            const Fields client(data, field(4), field(1) | field(2));
            require(client.number[4] == 1 && client.bytes[1].size() > 0 && client.bytes[1].size() <= 128);
            integration = client.text(1);
            instance = token();
            answer = id(integration, instance);
        } else if (verb == Get && path == "/api/v1/integration") {
            require(is(identity) && active() && Fields(data, 0, field(1)).text(1) == integration);
            answer = id(integration);
        } else if (verb == Subscribe && path == "/api/v1/integrations") {
            require(active() && type.isEmpty());
        } else if (verb == Set && path == "/api/v1/lighting/master_message_update") {
            require(is("lighting.api.MasterUpdateMessage"));
            const Fields batch(data, 0, field(1), 2);
            check(batch.bytes[1]);
            // The runtime may initialize before a game creates its window.
            // Acknowledge background updates without retaining any colors.
            if (focused) {
                auto colors = layer.colors;
                auto snapshot = saved;
                for (const auto item : batch.repeated)
                    update(item, colors, snapshot);
                layer = {!colors.isEmpty(), std::move(colors)};
                saved = std::move(snapshot);
            }
        } else if (verb == Set && path == "/api/v1/integration/deactivate") {
            require(is(details));
            check(data);
            answer = id(integration, instance);
            *this = {};
        } else {
            return {};
        }

        std::string response, result;
        protozero::pbf_writer(result).add_uint32(1, 1);
        protozero::pbf_writer reply(response);
        if (envelope.bytes[1].size())
            reply.add_string(1, envelope.text(1).toStdString());
        reply.add_uint32(2, verb);
        reply.add_string(3, path.toStdString());
        reply.add_bytes(5, result);
        if (!answer.empty())
            reply.add_bytes(6, answer);
        return QByteArray::fromStdString(response);
    } catch (const Invalid &) {
        return {};
    } catch (const protozero::exception &) {
        return {};
    }
}
} // namespace crosspoint::led
