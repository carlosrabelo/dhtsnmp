#include "snmp_agent.h"

#include <ESP8266WiFi.h>

namespace {

constexpr uint16_t kSnmpPort = 161;
constexpr size_t kRxBufSize = 512;
constexpr size_t kTxBufSize = 512;

// BER tags
constexpr uint8_t kTagSequence = 0x30;
constexpr uint8_t kTagInteger = 0x02;
constexpr uint8_t kTagOctetString = 0x04;
constexpr uint8_t kTagOid = 0x06;
constexpr uint8_t kTagGetRequest = 0xA0;
constexpr uint8_t kTagGetNextRequest = 0xA1;
constexpr uint8_t kTagGetResponse = 0xA2;
constexpr uint8_t kTagTimeTicks = 0x43;
constexpr uint8_t kTagNoSuchObject = 0x80;

// OID encodings (BER content only, without tag/length)
// 1.3.6.1.2.1.1.1.0 — sysDescr
const uint8_t kOidSysDescr[] PROGMEM = {0x2B, 0x06, 0x01, 0x02, 0x01, 0x01, 0x01, 0x00};
// 1.3.6.1.2.1.1.3.0 — sysUpTime
const uint8_t kOidSysUpTime[] PROGMEM = {0x2B, 0x06, 0x01, 0x02, 0x01, 0x01, 0x03, 0x00};
// 1.3.6.1.4.1.99999.1.1.0 — temperature (99999 BER = 0x86 0x8D 0x1F)
const uint8_t kOidTemp[] PROGMEM = {0x2B, 0x06, 0x01, 0x04, 0x01, 0x86, 0x8D, 0x1F, 0x01, 0x01, 0x00};
// 1.3.6.1.4.1.99999.1.2.0 — humidity
const uint8_t kOidHum[] PROGMEM = {0x2B, 0x06, 0x01, 0x04, 0x01, 0x86, 0x8D, 0x1F, 0x01, 0x02, 0x00};
// 1.3.6.1.4.1.99999.1.3.0 — free heap
const uint8_t kOidHeap[] PROGMEM = {0x2B, 0x06, 0x01, 0x04, 0x01, 0x86, 0x8D, 0x1F, 0x01, 0x03, 0x00};

const char kSysDescr[] PROGMEM = "dhtsnmp";

struct BerCursor {
    const uint8_t* data;
    int len;
    int pos;
};

bool readLength(BerCursor& c, int& outLen) {
    if (c.pos >= c.len) {
        return false;
    }
    uint8_t first = c.data[c.pos++];
    if ((first & 0x80) == 0) {
        outLen = first;
        return true;
    }
    int nbytes = first & 0x7F;
    if (nbytes == 0 || nbytes > 2 || c.pos + nbytes > c.len) {
        return false;
    }
    outLen = 0;
    for (int i = 0; i < nbytes; i++) {
        outLen = (outLen << 8) | c.data[c.pos++];
    }
    return true;
}

bool readTlv(BerCursor& c, uint8_t& tag, BerCursor& content) {
    if (c.pos >= c.len) {
        return false;
    }
    tag = c.data[c.pos++];
    int length = 0;
    if (!readLength(c, length)) {
        return false;
    }
    if (c.pos + length > c.len) {
        return false;
    }
    content.data = c.data + c.pos;
    content.len = length;
    content.pos = 0;
    c.pos += length;
    return true;
}

bool oidEquals(const uint8_t* oid, int oidLen, const uint8_t* expected, size_t expectedLen) {
    if ((size_t)oidLen != expectedLen) {
        return false;
    }
    for (size_t i = 0; i < expectedLen; i++) {
        if (oid[i] != pgm_read_byte(expected + i)) {
            return false;
        }
    }
    return true;
}

int writeLength(uint8_t* buf, int value) {
    if (value < 0x80) {
        buf[0] = (uint8_t)value;
        return 1;
    }
    if (value <= 0xFF) {
        buf[0] = 0x81;
        buf[1] = (uint8_t)value;
        return 2;
    }
    buf[0] = 0x82;
    buf[1] = (uint8_t)(value >> 8);
    buf[2] = (uint8_t)(value & 0xFF);
    return 3;
}

int writeInteger(uint8_t* buf, int32_t value) {
    uint8_t tmp[4];
    uint32_t u = (uint32_t)value;
    tmp[0] = (uint8_t)(u >> 24);
    tmp[1] = (uint8_t)(u >> 16);
    tmp[2] = (uint8_t)(u >> 8);
    tmp[3] = (uint8_t)u;

    int start = 0;
    while (start < 3) {
        bool redundantPositive = (tmp[start] == 0x00 && (tmp[start + 1] & 0x80) == 0);
        bool redundantNegative = (tmp[start] == 0xFF && (tmp[start + 1] & 0x80) != 0);
        if (!redundantPositive && !redundantNegative) {
            break;
        }
        start++;
    }
    int n = 4 - start;

    int pos = 0;
    buf[pos++] = kTagInteger;
    pos += writeLength(buf + pos, n);
    memcpy(buf + pos, tmp + start, n);
    return pos + n;
}

int writeUnsigned32(uint8_t* buf, uint8_t tag, uint32_t value) {
    uint8_t tmp[5];
    int n = 0;
    // SNMP unsigned may need leading 0x00 if high bit set
    if (value > 0x7FFFFFFFUL) {
        tmp[n++] = 0x00;
        tmp[n++] = (uint8_t)(value >> 24);
        tmp[n++] = (uint8_t)(value >> 16);
        tmp[n++] = (uint8_t)(value >> 8);
        tmp[n++] = (uint8_t)value;
    } else if (value > 0x7FFFFFUL) {
        tmp[n++] = (uint8_t)(value >> 24);
        tmp[n++] = (uint8_t)(value >> 16);
        tmp[n++] = (uint8_t)(value >> 8);
        tmp[n++] = (uint8_t)value;
    } else if (value > 0x7FFFUL) {
        tmp[n++] = (uint8_t)(value >> 16);
        tmp[n++] = (uint8_t)(value >> 8);
        tmp[n++] = (uint8_t)value;
    } else if (value > 0x7FUL) {
        tmp[n++] = (uint8_t)(value >> 8);
        tmp[n++] = (uint8_t)value;
    } else {
        tmp[n++] = (uint8_t)value;
    }

    int pos = 0;
    buf[pos++] = tag;
    pos += writeLength(buf + pos, n);
    memcpy(buf + pos, tmp, n);
    return pos + n;
}

int writeOctetString(uint8_t* buf, const char* str) {
    int n = strlen(str);
    int pos = 0;
    buf[pos++] = kTagOctetString;
    pos += writeLength(buf + pos, n);
    memcpy(buf + pos, str, n);
    return pos + n;
}

int writeNoSuchObject(uint8_t* buf) {
    buf[0] = kTagNoSuchObject;
    buf[1] = 0x00;
    return 2;
}

int writeValueForOid(uint8_t* buf, const uint8_t* oid, int oidLen, int temperature, int humidity,
                     bool valid) {
    if (oidEquals(oid, oidLen, kOidSysDescr, sizeof(kOidSysDescr))) {
        char descr[24];
        strncpy_P(descr, kSysDescr, sizeof(descr));
        descr[sizeof(descr) - 1] = '\0';
        return writeOctetString(buf, descr);
    }
    if (oidEquals(oid, oidLen, kOidSysUpTime, sizeof(kOidSysUpTime))) {
        // TimeTicks: hundredths of a second
        uint32_t ticks = millis() / 10;
        return writeUnsigned32(buf, kTagTimeTicks, ticks);
    }
    if (oidEquals(oid, oidLen, kOidTemp, sizeof(kOidTemp))) {
        return writeInteger(buf, valid ? temperature : 0);
    }
    if (oidEquals(oid, oidLen, kOidHum, sizeof(kOidHum))) {
        return writeInteger(buf, valid ? humidity : 0);
    }
    if (oidEquals(oid, oidLen, kOidHeap, sizeof(kOidHeap))) {
        return writeInteger(buf, (int32_t)ESP.getFreeHeap());
    }
    return writeNoSuchObject(buf);
}

}  // namespace

void SnmpAgent::begin(const char* community) {
    community_ = community;
    udp_.begin(kSnmpPort);
    Serial.print("SNMP agent listening on UDP ");
    Serial.println(kSnmpPort);
}

void SnmpAgent::setValues(int temperature, int humidity, bool valid) {
    temperature_ = temperature;
    humidity_ = humidity;
    valid_ = valid;
}

void SnmpAgent::loop() {
    // Drain several pending requests per call so Zabbix multi-OID polls
    // are not delayed by DHT scheduling in the main loop.
    for (int n = 0; n < 4; n++) {
        int packetSize = udp_.parsePacket();
        if (packetSize <= 0) {
            return;
        }
        if (packetSize > (int)kRxBufSize) {
            uint8_t discard[64];
            while (udp_.available()) {
                udp_.read(discard, sizeof(discard));
            }
            continue;
        }

        uint8_t rx[kRxBufSize];
        int len = udp_.read(rx, packetSize);
        if (len <= 0) {
            return;
        }

        handlePacket(rx, len, udp_.remoteIP(), udp_.remotePort());
    }
}

bool SnmpAgent::handlePacket(uint8_t* buf, int len, IPAddress remoteIp, uint16_t remotePort) {
    BerCursor root = {buf, len, 0};
    uint8_t tag = 0;
    BerCursor msg;
    if (!readTlv(root, tag, msg) || tag != kTagSequence) {
        return false;
    }

    // version
    BerCursor versionContent;
    if (!readTlv(msg, tag, versionContent) || tag != kTagInteger) {
        return false;
    }
    // Accept SNMPv1 (0) and SNMPv2c (1)
    int version = 0;
    for (int i = 0; i < versionContent.len; i++) {
        version = (version << 8) | versionContent.data[i];
    }
    if (version != 0 && version != 1) {
        return false;
    }

    // community
    BerCursor communityContent;
    if (!readTlv(msg, tag, communityContent) || tag != kTagOctetString) {
        return false;
    }
    if (community_ == nullptr) {
        return false;
    }
    size_t expectedLen = strlen(community_);
    if ((size_t)communityContent.len != expectedLen ||
        memcmp(communityContent.data, community_, expectedLen) != 0) {
        Serial.println("SNMP: bad community");
        return false;
    }

    // PDU
    BerCursor pdu;
    if (!readTlv(msg, tag, pdu)) {
        return false;
    }
    if (tag != kTagGetRequest && tag != kTagGetNextRequest) {
        // Only GET (and treat GetNext as noSuchObject responses)
        return false;
    }
    const bool isGetNext = (tag == kTagGetNextRequest);

    // request-id
    BerCursor reqIdContent;
    if (!readTlv(pdu, tag, reqIdContent) || tag != kTagInteger) {
        return false;
    }

    // error-status
    BerCursor errStatus;
    if (!readTlv(pdu, tag, errStatus) || tag != kTagInteger) {
        return false;
    }

    // error-index
    BerCursor errIndex;
    if (!readTlv(pdu, tag, errIndex) || tag != kTagInteger) {
        return false;
    }

    // varbind list
    BerCursor varbindList;
    if (!readTlv(pdu, tag, varbindList) || tag != kTagSequence) {
        return false;
    }

    // Build response
    uint8_t tx[kTxBufSize];
    uint8_t varbindsOut[384];
    int vbOutLen = 0;

    while (varbindList.pos < varbindList.len) {
        BerCursor vb;
        if (!readTlv(varbindList, tag, vb) || tag != kTagSequence) {
            return false;
        }

        BerCursor oidContent;
        if (!readTlv(vb, tag, oidContent) || tag != kTagOid) {
            return false;
        }

        // Skip request value (usually NULL)
        if (vb.pos < vb.len) {
            BerCursor unused;
            readTlv(vb, tag, unused);
        }

        uint8_t oneVb[96];
        int pos = 0;

        // OID
        oneVb[pos++] = kTagOid;
        pos += writeLength(oneVb + pos, oidContent.len);
        if (pos + oidContent.len > (int)sizeof(oneVb)) {
            return false;
        }
        memcpy(oneVb + pos, oidContent.data, oidContent.len);
        pos += oidContent.len;

        // Value
        if (isGetNext) {
            pos += writeNoSuchObject(oneVb + pos);
        } else {
            pos += writeValueForOid(oneVb + pos, oidContent.data, oidContent.len, temperature_,
                                    humidity_, valid_);
        }

        // Wrap as SEQUENCE
        uint8_t wrapped[112];
        int w = 0;
        wrapped[w++] = kTagSequence;
        w += writeLength(wrapped + w, pos);
        if (w + pos > (int)sizeof(wrapped) || vbOutLen + w + pos > (int)sizeof(varbindsOut)) {
            return false;
        }
        memcpy(wrapped + w, oneVb, pos);
        w += pos;

        memcpy(varbindsOut + vbOutLen, wrapped, w);
        vbOutLen += w;
    }

    // Assemble: SEQUENCE { version, community, GetResponse-PDU }
    uint8_t pduBody[448];
    int p = 0;

    // request-id (echo)
    pduBody[p++] = kTagInteger;
    p += writeLength(pduBody + p, reqIdContent.len);
    memcpy(pduBody + p, reqIdContent.data, reqIdContent.len);
    p += reqIdContent.len;

    // error-status = 0
    pduBody[p++] = kTagInteger;
    pduBody[p++] = 0x01;
    pduBody[p++] = 0x00;

    // error-index = 0
    pduBody[p++] = kTagInteger;
    pduBody[p++] = 0x01;
    pduBody[p++] = 0x00;

    // varbind list
    pduBody[p++] = kTagSequence;
    p += writeLength(pduBody + p, vbOutLen);
    if (p + vbOutLen > (int)sizeof(pduBody)) {
        return false;
    }
    memcpy(pduBody + p, varbindsOut, vbOutLen);
    p += vbOutLen;

    // GetResponse PDU
    uint8_t responsePdu[464];
    int rp = 0;
    responsePdu[rp++] = kTagGetResponse;
    rp += writeLength(responsePdu + rp, p);
    memcpy(responsePdu + rp, pduBody, p);
    rp += p;

    // Outer message
    int t = 0;
    // version INTEGER
    tx[t++] = kTagInteger;
    t += writeLength(tx + t, versionContent.len);
    memcpy(tx + t, versionContent.data, versionContent.len);
    t += versionContent.len;

    // community
    tx[t++] = kTagOctetString;
    t += writeLength(tx + t, communityContent.len);
    memcpy(tx + t, communityContent.data, communityContent.len);
    t += communityContent.len;

    memcpy(tx + t, responsePdu, rp);
    t += rp;

    // Wrap outer SEQUENCE
    uint8_t packet[kTxBufSize];
    int out = 0;
    packet[out++] = kTagSequence;
    out += writeLength(packet + out, t);
    if (out + t > (int)sizeof(packet)) {
        return false;
    }
    memcpy(packet + out, tx, t);
    out += t;

    udp_.beginPacket(remoteIp, remotePort);
    udp_.write(packet, out);
    udp_.endPacket();
    return true;
}
