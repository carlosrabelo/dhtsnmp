#include "snmp_protocol.h"

#include <string.h>

namespace {

// BER tags
constexpr uint8_t kTagSequence = 0x30;
constexpr uint8_t kTagInteger = 0x02;
constexpr uint8_t kTagOctetString = 0x04;
constexpr uint8_t kTagNull = 0x05;
constexpr uint8_t kTagOid = 0x06;
constexpr uint8_t kTagTimeTicks = 0x43;
constexpr uint8_t kTagNoSuchObject = 0x80;
constexpr uint8_t kTagEndOfMibView = 0x82;
constexpr uint8_t kTagGetRequest = 0xA0;
constexpr uint8_t kTagGetNextRequest = 0xA1;
constexpr uint8_t kTagGetResponse = 0xA2;

constexpr uint8_t kSnmpV1 = 0;
constexpr uint8_t kSnmpV2c = 1;
constexpr uint8_t kErrNoSuchName = 2;

constexpr size_t kMaxVarbinds = 16;
constexpr size_t kMaxReqIdLen = 16;

constexpr char kSysDescr[] = "dhtsnmp";

enum class OidKind : uint8_t {
    SysDescr,
    SysUpTime,
    Temperature,
    Humidity,
    FreeHeap,
    SensorStatus,
};

enum class ValueKind : uint8_t {
    OidEntry,
    Null,
    NoSuchObject,
    EndOfMibView,
};

struct OidEntry {
    const uint8_t* oid;
    uint8_t oidLen;
    OidKind kind;
};

// OID encodings (BER content only, without tag/length), strictly sorted.
// 1.3.6.1.2.1.1.1.0 — sysDescr
const uint8_t kOidSysDescr[] = {0x2B, 0x06, 0x01, 0x02, 0x01, 0x01, 0x01, 0x00};
// 1.3.6.1.2.1.1.3.0 — sysUpTime
const uint8_t kOidSysUpTime[] = {0x2B, 0x06, 0x01, 0x02, 0x01, 0x01, 0x03, 0x00};
// 1.3.6.1.4.1.99999.1.1.0 — temperature (99999 BER = 0x86 0x8D 0x1F)
const uint8_t kOidTemp[] = {0x2B, 0x06, 0x01, 0x04, 0x01, 0x86, 0x8D, 0x1F, 0x01, 0x01, 0x00};
// 1.3.6.1.4.1.99999.1.2.0 — humidity
const uint8_t kOidHum[] = {0x2B, 0x06, 0x01, 0x04, 0x01, 0x86, 0x8D, 0x1F, 0x01, 0x02, 0x00};
// 1.3.6.1.4.1.99999.1.3.0 — free heap
const uint8_t kOidHeap[] = {0x2B, 0x06, 0x01, 0x04, 0x01, 0x86, 0x8D, 0x1F, 0x01, 0x03, 0x00};
// 1.3.6.1.4.1.99999.1.4.0 — sensor status (1 valid, 0 invalid)
const uint8_t kOidStatus[] = {0x2B, 0x06, 0x01, 0x04, 0x01, 0x86, 0x8D, 0x1F, 0x01, 0x04, 0x00};

const OidEntry kOidTable[] = {
    {kOidSysDescr, static_cast<uint8_t>(sizeof(kOidSysDescr)), OidKind::SysDescr},
    {kOidSysUpTime, static_cast<uint8_t>(sizeof(kOidSysUpTime)), OidKind::SysUpTime},
    {kOidTemp, static_cast<uint8_t>(sizeof(kOidTemp)), OidKind::Temperature},
    {kOidHum, static_cast<uint8_t>(sizeof(kOidHum)), OidKind::Humidity},
    {kOidHeap, static_cast<uint8_t>(sizeof(kOidHeap)), OidKind::FreeHeap},
    {kOidStatus, static_cast<uint8_t>(sizeof(kOidStatus)), OidKind::SensorStatus},
};

constexpr size_t kOidTableCount = sizeof(kOidTable) / sizeof(kOidTable[0]);

struct BerCursor {
    const uint8_t* data;
    size_t len;
    size_t pos;
};

struct ResolvedVb {
    const uint8_t* reqOid;
    uint16_t reqOidLen;
    const uint8_t* respOid;
    uint16_t respOidLen;
    ValueKind valKind;
    OidKind oidKind;
};

bool readLength(BerCursor& c, size_t& outLen) {
    if (c.pos >= c.len) {
        return false;
    }
    uint8_t first = c.data[c.pos++];
    if ((first & 0x80) == 0) {
        outLen = first;
        return true;
    }
    size_t nbytes = first & 0x7F;
    if (nbytes == 0 || nbytes > 2 || nbytes > c.len - c.pos) {
        return false;
    }
    outLen = 0;
    for (size_t i = 0; i < nbytes; i++) {
        outLen = (outLen << 8) | c.data[c.pos++];
    }
    return true;
}

bool readTlv(BerCursor& c, uint8_t& tag, BerCursor& content) {
    if (c.pos >= c.len) {
        return false;
    }
    tag = c.data[c.pos++];
    size_t length = 0;
    if (!readLength(c, length)) {
        return false;
    }
    if (length > c.len - c.pos) {
        return false;
    }
    content.data = c.data + c.pos;
    content.len = length;
    content.pos = 0;
    c.pos += length;
    return true;
}

bool readSubId(const uint8_t* oid, size_t len, size_t& pos, uint32_t& out) {
    if (pos >= len) {
        return false;
    }
    // Reject non-minimal base-128 encoding (leading 0x80).
    if (oid[pos] == 0x80) {
        return false;
    }
    uint32_t val = 0;
    while (pos < len) {
        uint8_t b = oid[pos++];
        if (val > (0xFFFFFFFFUL >> 7)) {
            return false;
        }
        val = (val << 7) | (b & 0x7F);
        if ((b & 0x80) == 0) {
            out = val;
            return true;
        }
    }
    // Truncated multi-byte sub-identifier.
    return false;
}

bool isValidOid(const uint8_t* oid, size_t len) {
    if (len == 0) {
        return false;
    }
    size_t pos = 0;
    uint32_t sub = 0;
    while (pos < len) {
        if (!readSubId(oid, len, pos, sub)) {
            return false;
        }
    }
    return true;
}

// Lexicographic comparison of two validated BER OID contents.
// Returns <0 if a < b, 0 if a == b, >0 if a > b.
int compareOid(const uint8_t* a, size_t aLen, const uint8_t* b, size_t bLen) {
    size_t pa = 0;
    size_t pb = 0;
    while (pa < aLen && pb < bLen) {
        uint32_t sa = 0;
        uint32_t sb = 0;
        if (!readSubId(a, aLen, pa, sa) || !readSubId(b, bLen, pb, sb)) {
            return 0;
        }
        if (sa < sb) {
            return -1;
        }
        if (sa > sb) {
            return 1;
        }
    }
    if (pa < aLen) {
        return 1;
    }
    if (pb < bLen) {
        return -1;
    }
    return 0;
}

size_t berLengthSize(size_t valueLen) {
    if (valueLen < 0x80) {
        return 1;
    }
    if (valueLen <= 0xFF) {
        return 2;
    }
    return 3;
}

size_t tlvSize(size_t contentLen) {
    return 1 + berLengthSize(contentLen) + contentLen;
}

size_t encodeIntegerBytes(int32_t value, uint8_t out[4]) {
    uint32_t u = static_cast<uint32_t>(value);
    uint8_t tmp[4] = {
        static_cast<uint8_t>(u >> 24),
        static_cast<uint8_t>(u >> 16),
        static_cast<uint8_t>(u >> 8),
        static_cast<uint8_t>(u),
    };
    size_t start = 0;
    while (start < 3) {
        bool redundantPos = (tmp[start] == 0x00 && (tmp[start + 1] & 0x80) == 0);
        bool redundantNeg = (tmp[start] == 0xFF && (tmp[start + 1] & 0x80) != 0);
        if (!redundantPos && !redundantNeg) {
            break;
        }
        start++;
    }
    size_t n = 4 - start;
    memcpy(out, tmp + start, n);
    return n;
}

size_t encodeUnsigned32Bytes(uint32_t value, uint8_t out[5]) {
    size_t n = 0;
    if (value > 0x7FFFFFFFUL) {
        out[n++] = 0x00;
        out[n++] = static_cast<uint8_t>(value >> 24);
        out[n++] = static_cast<uint8_t>(value >> 16);
        out[n++] = static_cast<uint8_t>(value >> 8);
        out[n++] = static_cast<uint8_t>(value);
    } else if (value > 0x7FFFFFUL) {
        out[n++] = static_cast<uint8_t>(value >> 24);
        out[n++] = static_cast<uint8_t>(value >> 16);
        out[n++] = static_cast<uint8_t>(value >> 8);
        out[n++] = static_cast<uint8_t>(value);
    } else if (value > 0x7FFFUL) {
        out[n++] = static_cast<uint8_t>(value >> 16);
        out[n++] = static_cast<uint8_t>(value >> 8);
        out[n++] = static_cast<uint8_t>(value);
    } else if (value > 0x7FUL) {
        out[n++] = static_cast<uint8_t>(value >> 8);
        out[n++] = static_cast<uint8_t>(value);
    } else {
        out[n++] = static_cast<uint8_t>(value);
    }
    return n;
}

size_t valueTlvSize(const ResolvedVb& vb, const SnmpSnapshot& snapshot) {
    uint8_t tmp[5];
    switch (vb.valKind) {
        case ValueKind::Null:
        case ValueKind::NoSuchObject:
        case ValueKind::EndOfMibView:
            return 2;
        case ValueKind::OidEntry:
            switch (vb.oidKind) {
                case OidKind::SysDescr:
                    return tlvSize(sizeof(kSysDescr) - 1);
                case OidKind::SysUpTime:
                    return tlvSize(encodeUnsigned32Bytes(snapshot.uptimeTicks, tmp));
                case OidKind::Temperature:
                    return tlvSize(encodeIntegerBytes(snapshot.sensorValid ? snapshot.temperature : 0, tmp));
                case OidKind::Humidity:
                    return tlvSize(encodeIntegerBytes(snapshot.sensorValid ? snapshot.humidity : 0, tmp));
                case OidKind::FreeHeap:
                    return tlvSize(encodeIntegerBytes(static_cast<int32_t>(snapshot.freeHeap & 0x7FFFFFFFUL), tmp));
                case OidKind::SensorStatus:
                    return tlvSize(encodeIntegerBytes(snapshot.sensorValid ? 1 : 0, tmp));
            }
            break;
    }
    return 2;
}

struct BufWriter {
    uint8_t* buf;
    size_t cap;
    size_t pos;
    bool ok;

    void writeByte(uint8_t b) {
        if (!ok || pos >= cap) {
            ok = false;
            return;
        }
        buf[pos++] = b;
    }

    void writeBytes(const uint8_t* src, size_t n) {
        if (!ok || n > cap - pos) {
            ok = false;
            return;
        }
        if (n > 0) {
            memcpy(buf + pos, src, n);
            pos += n;
        }
    }

    void writeLength(size_t valueLen) {
        if (valueLen < 0x80) {
            writeByte(static_cast<uint8_t>(valueLen));
        } else if (valueLen <= 0xFF) {
            writeByte(0x81);
            writeByte(static_cast<uint8_t>(valueLen));
        } else if (valueLen <= 0xFFFF) {
            writeByte(0x82);
            writeByte(static_cast<uint8_t>(valueLen >> 8));
            writeByte(static_cast<uint8_t>(valueLen & 0xFF));
        } else {
            ok = false;
        }
    }

    void writeInteger(int32_t value) {
        uint8_t tmp[4];
        size_t n = encodeIntegerBytes(value, tmp);
        writeByte(kTagInteger);
        writeLength(n);
        writeBytes(tmp, n);
    }

    void writeUnsigned32(uint8_t tag, uint32_t value) {
        uint8_t tmp[5];
        size_t n = encodeUnsigned32Bytes(value, tmp);
        writeByte(tag);
        writeLength(n);
        writeBytes(tmp, n);
    }

    void writeOctetString(const uint8_t* data, size_t len) {
        writeByte(kTagOctetString);
        writeLength(len);
        writeBytes(data, len);
    }

    void writeOid(const uint8_t* data, size_t len) {
        writeByte(kTagOid);
        writeLength(len);
        writeBytes(data, len);
    }

    void writeRawInteger(const uint8_t* data, size_t len) {
        writeByte(kTagInteger);
        writeLength(len);
        writeBytes(data, len);
    }

    void writeEmptyTag(uint8_t tag) {
        writeByte(tag);
        writeByte(0x00);
    }
};

void writeValue(BufWriter& w, const ResolvedVb& vb, const SnmpSnapshot& snapshot) {
    switch (vb.valKind) {
        case ValueKind::Null:
            w.writeEmptyTag(kTagNull);
            return;
        case ValueKind::NoSuchObject:
            w.writeEmptyTag(kTagNoSuchObject);
            return;
        case ValueKind::EndOfMibView:
            w.writeEmptyTag(kTagEndOfMibView);
            return;
        case ValueKind::OidEntry:
            switch (vb.oidKind) {
                case OidKind::SysDescr:
                    w.writeOctetString(reinterpret_cast<const uint8_t*>(kSysDescr),
                                       sizeof(kSysDescr) - 1);
                    return;
                case OidKind::SysUpTime:
                    w.writeUnsigned32(kTagTimeTicks, snapshot.uptimeTicks);
                    return;
                case OidKind::Temperature:
                    w.writeInteger(snapshot.sensorValid ? snapshot.temperature : 0);
                    return;
                case OidKind::Humidity:
                    w.writeInteger(snapshot.sensorValid ? snapshot.humidity : 0);
                    return;
                case OidKind::FreeHeap:
                    w.writeInteger(static_cast<int32_t>(snapshot.freeHeap & 0x7FFFFFFFUL));
                    return;
                case OidKind::SensorStatus:
                    w.writeInteger(snapshot.sensorValid ? 1 : 0);
                    return;
            }
            break;
    }
    w.ok = false;
}

}  // namespace

size_t snmpHandlePacket(const uint8_t* req, size_t reqLen, const char* community,
                        const SnmpSnapshot& snapshot, uint8_t* resp, size_t respCap) {
    if (req == nullptr || reqLen == 0 || community == nullptr || resp == nullptr || respCap == 0) {
        return 0;
    }

    BerCursor root = {req, reqLen, 0};
    uint8_t tag = 0;
    BerCursor msg;
    if (!readTlv(root, tag, msg) || tag != kTagSequence || root.pos != root.len) {
        return 0;
    }

    // version (strictly 1-byte SNMPv1=0 or SNMPv2c=1)
    BerCursor versionContent;
    if (!readTlv(msg, tag, versionContent) || tag != kTagInteger || versionContent.len != 1) {
        return 0;
    }
    uint8_t version = versionContent.data[0];
    if (version != kSnmpV1 && version != kSnmpV2c) {
        return 0;
    }

    // community
    BerCursor communityContent;
    if (!readTlv(msg, tag, communityContent) || tag != kTagOctetString) {
        return 0;
    }
    size_t expectedCommunityLen = strlen(community);
    if (communityContent.len != expectedCommunityLen ||
        memcmp(communityContent.data, community, expectedCommunityLen) != 0) {
        return 0;
    }

    // PDU
    BerCursor pdu;
    if (!readTlv(msg, tag, pdu) || msg.pos != msg.len) {
        return 0;
    }
    if (tag != kTagGetRequest && tag != kTagGetNextRequest) {
        return 0;
    }
    const bool isGetNext = (tag == kTagGetNextRequest);

    // request-id
    BerCursor reqIdContent;
    if (!readTlv(pdu, tag, reqIdContent) || tag != kTagInteger || reqIdContent.len < 1 ||
        reqIdContent.len > kMaxReqIdLen) {
        return 0;
    }

    // error-status
    BerCursor errStatusContent;
    if (!readTlv(pdu, tag, errStatusContent) || tag != kTagInteger) {
        return 0;
    }

    // error-index
    BerCursor errIndexContent;
    if (!readTlv(pdu, tag, errIndexContent) || tag != kTagInteger) {
        return 0;
    }

    // varbind list
    BerCursor varbindList;
    if (!readTlv(pdu, tag, varbindList) || tag != kTagSequence || pdu.pos != pdu.len) {
        return 0;
    }

    // Pass 1: validate and resolve all varbinds without intermediate buffers.
    ResolvedVb vbs[kMaxVarbinds];
    size_t vbCount = 0;
    int32_t respErrorStatus = 0;
    int32_t respErrorIndex = 0;

    while (varbindList.pos < varbindList.len) {
        if (vbCount >= kMaxVarbinds) {
            return 0;
        }
        BerCursor vb;
        if (!readTlv(varbindList, tag, vb) || tag != kTagSequence) {
            return 0;
        }
        BerCursor oidContent;
        if (!readTlv(vb, tag, oidContent) || tag != kTagOid || oidContent.len > 0xFFFF ||
            !isValidOid(oidContent.data, oidContent.len)) {
            return 0;
        }
        if (vb.pos < vb.len) {
            BerCursor unused;
            if (!readTlv(vb, tag, unused) || vb.pos != vb.len) {
                return 0;
            }
        }

        ResolvedVb& out = vbs[vbCount];
        out.reqOid = oidContent.data;
        out.reqOidLen = static_cast<uint16_t>(oidContent.len);
        out.respOid = oidContent.data;
        out.respOidLen = static_cast<uint16_t>(oidContent.len);
        out.valKind = ValueKind::NoSuchObject;
        out.oidKind = OidKind::SysDescr;

        bool found = false;
        if (!isGetNext) {
            for (size_t i = 0; i < kOidTableCount; i++) {
                const OidEntry& entry = kOidTable[i];
                if (oidContent.len == entry.oidLen &&
                    memcmp(oidContent.data, entry.oid, entry.oidLen) == 0) {
                    out.respOid = entry.oid;
                    out.respOidLen = entry.oidLen;
                    out.valKind = ValueKind::OidEntry;
                    out.oidKind = entry.kind;
                    found = true;
                    break;
                }
            }
        } else {
            for (size_t i = 0; i < kOidTableCount; i++) {
                const OidEntry& entry = kOidTable[i];
                if (compareOid(oidContent.data, oidContent.len, entry.oid, entry.oidLen) < 0) {
                    out.respOid = entry.oid;
                    out.respOidLen = entry.oidLen;
                    out.valKind = ValueKind::OidEntry;
                    out.oidKind = entry.kind;
                    found = true;
                    break;
                }
            }
        }

        if (!found) {
            if (version == kSnmpV1) {
                if (respErrorStatus == 0) {
                    respErrorStatus = kErrNoSuchName;
                    respErrorIndex = static_cast<int32_t>(vbCount + 1);
                }
                out.valKind = ValueKind::Null;
            } else {
                out.valKind = isGetNext ? ValueKind::EndOfMibView : ValueKind::NoSuchObject;
            }
        }

        vbCount++;
    }

    // RFC 1157: on SNMPv1 error, echo the original varbinds with NULL values.
    if (version == kSnmpV1 && respErrorStatus != 0) {
        for (size_t i = 0; i < vbCount; i++) {
            vbs[i].respOid = vbs[i].reqOid;
            vbs[i].respOidLen = vbs[i].reqOidLen;
            vbs[i].valKind = ValueKind::Null;
        }
    }

    // Compute exact bottom-up sizes.
    uint8_t tmp[4];
    size_t vbListContentLen = 0;
    for (size_t i = 0; i < vbCount; i++) {
        size_t vbContentLen = tlvSize(vbs[i].respOidLen) + valueTlvSize(vbs[i], snapshot);
        vbListContentLen += tlvSize(vbContentLen);
    }

    size_t errStatusLen = encodeIntegerBytes(respErrorStatus, tmp);
    size_t errIndexLen = encodeIntegerBytes(respErrorIndex, tmp);
    size_t pduContentLen = tlvSize(reqIdContent.len) + tlvSize(errStatusLen) +
                           tlvSize(errIndexLen) + tlvSize(vbListContentLen);

    size_t msgContentLen = tlvSize(versionContent.len) + tlvSize(communityContent.len) +
                           tlvSize(pduContentLen);
    size_t totalLen = tlvSize(msgContentLen);

    if (totalLen > respCap || msgContentLen > 0xFFFF || pduContentLen > 0xFFFF ||
        vbListContentLen > 0xFFFF) {
        return 0;
    }

    // Pass 2: write directly into resp with bounds checks.
    BufWriter w = {resp, respCap, 0, true};
    w.writeByte(kTagSequence);
    w.writeLength(msgContentLen);
    w.writeRawInteger(versionContent.data, versionContent.len);
    w.writeOctetString(communityContent.data, communityContent.len);

    w.writeByte(kTagGetResponse);
    w.writeLength(pduContentLen);
    w.writeRawInteger(reqIdContent.data, reqIdContent.len);
    w.writeInteger(respErrorStatus);
    w.writeInteger(respErrorIndex);

    w.writeByte(kTagSequence);
    w.writeLength(vbListContentLen);
    for (size_t i = 0; i < vbCount; i++) {
        size_t vbContentLen = tlvSize(vbs[i].respOidLen) + valueTlvSize(vbs[i], snapshot);
        w.writeByte(kTagSequence);
        w.writeLength(vbContentLen);
        w.writeOid(vbs[i].respOid, vbs[i].respOidLen);
        writeValue(w, vbs[i], snapshot);
    }

    if (!w.ok || w.pos != totalLen) {
        return 0;
    }
    return w.pos;
}
