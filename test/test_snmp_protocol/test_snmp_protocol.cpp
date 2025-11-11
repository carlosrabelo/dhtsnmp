#include <string.h>
#include <vector>
#include <unity.h>

#include "snmp_protocol.h"

namespace {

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
constexpr uint8_t kTagSetRequest = 0xA3;

const std::vector<uint8_t> kOidRoot = {0x2B, 0x06, 0x01};
const std::vector<uint8_t> kOidSysDescr = {0x2B, 0x06, 0x01, 0x02, 0x01, 0x01, 0x01, 0x00};
const std::vector<uint8_t> kOidSysUpTime = {0x2B, 0x06, 0x01, 0x02, 0x01, 0x01, 0x03, 0x00};
const std::vector<uint8_t> kOidTemp = {0x2B, 0x06, 0x01, 0x04, 0x01, 0x86, 0x8D, 0x1F, 0x01, 0x01, 0x00};
const std::vector<uint8_t> kOidHum = {0x2B, 0x06, 0x01, 0x04, 0x01, 0x86, 0x8D, 0x1F, 0x01, 0x02, 0x00};
const std::vector<uint8_t> kOidHeap = {0x2B, 0x06, 0x01, 0x04, 0x01, 0x86, 0x8D, 0x1F, 0x01, 0x03, 0x00};
const std::vector<uint8_t> kOidStatus = {0x2B, 0x06, 0x01, 0x04, 0x01, 0x86, 0x8D, 0x1F, 0x01, 0x04, 0x00};
const std::vector<uint8_t> kOidUnknown = {0x2B, 0x06, 0x01, 0x04, 0x01, 0x86, 0x8D, 0x1F, 0x09, 0x09, 0x00};

std::vector<uint8_t> encodeLen(size_t len) {
    if (len < 0x80) {
        return {static_cast<uint8_t>(len)};
    }
    if (len <= 0xFF) {
        return {0x81, static_cast<uint8_t>(len)};
    }
    return {0x82, static_cast<uint8_t>(len >> 8), static_cast<uint8_t>(len & 0xFF)};
}

std::vector<uint8_t> tlv(uint8_t tag, const std::vector<uint8_t>& body) {
    std::vector<uint8_t> out;
    out.push_back(tag);
    auto l = encodeLen(body.size());
    out.insert(out.end(), l.begin(), l.end());
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

std::vector<uint8_t> buildRequest(const std::vector<uint8_t>& versionBytes, const char* community,
                                  uint8_t pduTag, const std::vector<uint8_t>& reqIdBytes,
                                  const std::vector<std::vector<uint8_t>>& oids) {
    std::vector<uint8_t> vbList;
    for (const auto& oid : oids) {
        std::vector<uint8_t> vb;
        auto oidTlv = tlv(kTagOid, oid);
        vb.insert(vb.end(), oidTlv.begin(), oidTlv.end());
        vb.push_back(kTagNull);
        vb.push_back(0x00);
        auto wrapped = tlv(kTagSequence, vb);
        vbList.insert(vbList.end(), wrapped.begin(), wrapped.end());
    }

    std::vector<uint8_t> pduBody;
    auto reqIdTlv = tlv(kTagInteger, reqIdBytes);
    auto zeroTlv = tlv(kTagInteger, {0x00});
    auto vbListTlv = tlv(kTagSequence, vbList);
    pduBody.insert(pduBody.end(), reqIdTlv.begin(), reqIdTlv.end());
    pduBody.insert(pduBody.end(), zeroTlv.begin(), zeroTlv.end());
    pduBody.insert(pduBody.end(), zeroTlv.begin(), zeroTlv.end());
    pduBody.insert(pduBody.end(), vbListTlv.begin(), vbListTlv.end());

    std::vector<uint8_t> msg;
    auto verTlv = tlv(kTagInteger, versionBytes);
    std::vector<uint8_t> commBytes(community, community + strlen(community));
    auto commTlv = tlv(kTagOctetString, commBytes);
    auto pduTlv = tlv(pduTag, pduBody);
    msg.insert(msg.end(), verTlv.begin(), verTlv.end());
    msg.insert(msg.end(), commTlv.begin(), commTlv.end());
    msg.insert(msg.end(), pduTlv.begin(), pduTlv.end());

    return tlv(kTagSequence, msg);
}

struct Cursor {
    const uint8_t* data;
    size_t len;
    size_t pos;
};

bool nextTlv(Cursor& c, uint8_t& tag, Cursor& body) {
    if (c.pos >= c.len) {
        return false;
    }
    tag = c.data[c.pos++];
    if (c.pos >= c.len) {
        return false;
    }
    uint8_t first = c.data[c.pos++];
    size_t len = 0;
    if ((first & 0x80) == 0) {
        len = first;
    } else {
        size_t nb = first & 0x7F;
        if (nb == 0 || nb > 2 || nb > c.len - c.pos) {
            return false;
        }
        for (size_t i = 0; i < nb; i++) {
            len = (len << 8) | c.data[c.pos++];
        }
    }
    if (len > c.len - c.pos) {
        return false;
    }
    body = {c.data + c.pos, len, 0};
    c.pos += len;
    return true;
}

int32_t decodeInt(const Cursor& c) {
    int32_t val = (c.len > 0 && (c.data[0] & 0x80) != 0) ? -1 : 0;
    for (size_t i = 0; i < c.len; i++) {
        val = (val << 8) | c.data[i];
    }
    return val;
}

uint32_t decodeUint(const Cursor& c) {
    uint32_t val = 0;
    for (size_t i = 0; i < c.len; i++) {
        val = (val << 8) | c.data[i];
    }
    return val;
}

struct ParsedVb {
    std::vector<uint8_t> oid;
    uint8_t valTag;
    std::vector<uint8_t> valBytes;
};

struct ParsedResponse {
    uint8_t version;
    int32_t errorStatus;
    int32_t errorIndex;
    std::vector<ParsedVb> vbs;
};

bool parseResponse(const uint8_t* buf, size_t len, ParsedResponse& out) {
    Cursor root = {buf, len, 0};
    uint8_t tag = 0;
    Cursor msg;
    if (!nextTlv(root, tag, msg) || tag != kTagSequence || root.pos != root.len) {
        return false;
    }
    Cursor ver, comm, pdu;
    if (!nextTlv(msg, tag, ver) || tag != kTagInteger || ver.len != 1) {
        return false;
    }
    out.version = ver.data[0];
    if (!nextTlv(msg, tag, comm) || tag != kTagOctetString) {
        return false;
    }
    if (!nextTlv(msg, tag, pdu) || tag != kTagGetResponse || msg.pos != msg.len) {
        return false;
    }
    Cursor reqId, errStatus, errIndex, vbList;
    if (!nextTlv(pdu, tag, reqId) || tag != kTagInteger) {
        return false;
    }
    if (!nextTlv(pdu, tag, errStatus) || tag != kTagInteger) {
        return false;
    }
    if (!nextTlv(pdu, tag, errIndex) || tag != kTagInteger) {
        return false;
    }
    out.errorStatus = decodeInt(errStatus);
    out.errorIndex = decodeInt(errIndex);
    if (!nextTlv(pdu, tag, vbList) || tag != kTagSequence || pdu.pos != pdu.len) {
        return false;
    }
    out.vbs.clear();
    while (vbList.pos < vbList.len) {
        Cursor vb, oid, val;
        if (!nextTlv(vbList, tag, vb) || tag != kTagSequence) {
            return false;
        }
        if (!nextTlv(vb, tag, oid) || tag != kTagOid) {
            return false;
        }
        if (!nextTlv(vb, tag, val) || vb.pos != vb.len) {
            return false;
        }
        ParsedVb pvb;
        pvb.oid.assign(oid.data, oid.data + oid.len);
        pvb.valTag = tag;
        pvb.valBytes.assign(val.data, val.data + val.len);
        out.vbs.push_back(pvb);
    }
    return true;
}

}  // namespace

void setUp() {}
void tearDown() {}

static void test_v2c_get_all_oids() {
    auto req = buildRequest({1}, "public", kTagGetRequest, {0x01, 0x23},
                            {kOidSysDescr, kOidSysUpTime, kOidTemp, kOidHum, kOidHeap, kOidStatus});
    SnmpSnapshot snap = {-25, 63, true, 45000, 0x80001234UL};
    uint8_t resp[512];
    size_t n = snmpHandlePacket(req.data(), req.size(), "public", snap, resp, sizeof(resp));
    TEST_ASSERT_GREATER_THAN(0, n);

    ParsedResponse pr;
    TEST_ASSERT_TRUE(parseResponse(resp, n, pr));
    TEST_ASSERT_EQUAL_UINT8(1, pr.version);
    TEST_ASSERT_EQUAL_INT32(0, pr.errorStatus);
    TEST_ASSERT_EQUAL_INT32(0, pr.errorIndex);
    TEST_ASSERT_EQUAL_UINT(6, pr.vbs.size());

    // sysDescr
    TEST_ASSERT_EQUAL_UINT8(kTagOctetString, pr.vbs[0].valTag);
    TEST_ASSERT_EQUAL_UINT(7, pr.vbs[0].valBytes.size());
    TEST_ASSERT_EQUAL_MEMORY("dhtsnmp", pr.vbs[0].valBytes.data(), 7);

    // sysUpTime (high bit set => leading 0x00)
    TEST_ASSERT_EQUAL_UINT8(kTagTimeTicks, pr.vbs[1].valTag);
    TEST_ASSERT_EQUAL_UINT(5, pr.vbs[1].valBytes.size());
    TEST_ASSERT_EQUAL_UINT8(0x00, pr.vbs[1].valBytes[0]);
    TEST_ASSERT_EQUAL_UINT32(0x80001234UL, decodeUint({pr.vbs[1].valBytes.data(), pr.vbs[1].valBytes.size(), 0}));

    // temperature (-25)
    TEST_ASSERT_EQUAL_UINT8(kTagInteger, pr.vbs[2].valTag);
    TEST_ASSERT_EQUAL_INT32(-25, decodeInt({pr.vbs[2].valBytes.data(), pr.vbs[2].valBytes.size(), 0}));

    // humidity (63)
    TEST_ASSERT_EQUAL_UINT8(kTagInteger, pr.vbs[3].valTag);
    TEST_ASSERT_EQUAL_INT32(63, decodeInt({pr.vbs[3].valBytes.data(), pr.vbs[3].valBytes.size(), 0}));

    // freeHeap (45000)
    TEST_ASSERT_EQUAL_UINT8(kTagInteger, pr.vbs[4].valTag);
    TEST_ASSERT_EQUAL_INT32(45000, decodeInt({pr.vbs[4].valBytes.data(), pr.vbs[4].valBytes.size(), 0}));

    // sensorStatus (1)
    TEST_ASSERT_EQUAL_UINT8(kTagInteger, pr.vbs[5].valTag);
    TEST_ASSERT_EQUAL_INT32(1, decodeInt({pr.vbs[5].valBytes.data(), pr.vbs[5].valBytes.size(), 0}));
}

static void test_invalid_sensor_returns_zeros() {
    auto req = buildRequest({1}, "public", kTagGetRequest, {0x02},
                            {kOidTemp, kOidHum, kOidStatus});
    SnmpSnapshot snap = {27, 80, false, 30000, 123};
    uint8_t resp[512];
    size_t n = snmpHandlePacket(req.data(), req.size(), "public", snap, resp, sizeof(resp));
    TEST_ASSERT_GREATER_THAN(0, n);

    ParsedResponse pr;
    TEST_ASSERT_TRUE(parseResponse(resp, n, pr));
    TEST_ASSERT_EQUAL_UINT(3, pr.vbs.size());
    TEST_ASSERT_EQUAL_INT32(0, decodeInt({pr.vbs[0].valBytes.data(), pr.vbs[0].valBytes.size(), 0}));
    TEST_ASSERT_EQUAL_INT32(0, decodeInt({pr.vbs[1].valBytes.data(), pr.vbs[1].valBytes.size(), 0}));
    TEST_ASSERT_EQUAL_INT32(0, decodeInt({pr.vbs[2].valBytes.data(), pr.vbs[2].valBytes.size(), 0}));
}

static void test_v2c_unknown_oid_and_v1_no_such_name() {
    SnmpSnapshot snap = {22, 50, true, 32000, 100};
    uint8_t resp[512];

    // SNMPv2c: noSuchObject
    auto reqV2 = buildRequest({1}, "public", kTagGetRequest, {0x03}, {kOidUnknown});
    size_t n2 = snmpHandlePacket(reqV2.data(), reqV2.size(), "public", snap, resp, sizeof(resp));
    TEST_ASSERT_GREATER_THAN(0, n2);
    ParsedResponse pr2;
    TEST_ASSERT_TRUE(parseResponse(resp, n2, pr2));
    TEST_ASSERT_EQUAL_INT32(0, pr2.errorStatus);
    TEST_ASSERT_EQUAL_UINT8(kTagNoSuchObject, pr2.vbs[0].valTag);
    TEST_ASSERT_EQUAL_UINT(0, pr2.vbs[0].valBytes.size());

    // SNMPv1: error-status=2, error-index=2, all values NULL
    auto reqV1 = buildRequest({0}, "public", kTagGetRequest, {0x04}, {kOidTemp, kOidUnknown});
    size_t n1 = snmpHandlePacket(reqV1.data(), reqV1.size(), "public", snap, resp, sizeof(resp));
    TEST_ASSERT_GREATER_THAN(0, n1);
    ParsedResponse pr1;
    TEST_ASSERT_TRUE(parseResponse(resp, n1, pr1));
    TEST_ASSERT_EQUAL_UINT8(0, pr1.version);
    TEST_ASSERT_EQUAL_INT32(2, pr1.errorStatus);
    TEST_ASSERT_EQUAL_INT32(2, pr1.errorIndex);
    TEST_ASSERT_EQUAL_UINT(2, pr1.vbs.size());
    TEST_ASSERT_EQUAL_UINT8(kTagNull, pr1.vbs[0].valTag);
    TEST_ASSERT_EQUAL_UINT8(kTagNull, pr1.vbs[1].valTag);
}

static void test_v2c_walk_getnext_and_v1_end() {
    SnmpSnapshot snap = {18, 40, true, 31000, 55};
    uint8_t resp[512];

    const std::vector<std::vector<uint8_t>> expected = {
        kOidSysDescr, kOidSysUpTime, kOidTemp, kOidHum, kOidHeap, kOidStatus,
    };

    std::vector<uint8_t> current = kOidRoot;
    for (const auto& expOid : expected) {
        auto req = buildRequest({1}, "public", kTagGetNextRequest, {0x10}, {current});
        size_t n = snmpHandlePacket(req.data(), req.size(), "public", snap, resp, sizeof(resp));
        TEST_ASSERT_GREATER_THAN(0, n);
        ParsedResponse pr;
        TEST_ASSERT_TRUE(parseResponse(resp, n, pr));
        TEST_ASSERT_EQUAL_INT32(0, pr.errorStatus);
        TEST_ASSERT_EQUAL_UINT(expOid.size(), pr.vbs[0].oid.size());
        TEST_ASSERT_EQUAL_MEMORY(expOid.data(), pr.vbs[0].oid.data(), expOid.size());
        current = pr.vbs[0].oid;
    }

    // After last OID: v2c returns endOfMibView
    auto reqEndV2 = buildRequest({1}, "public", kTagGetNextRequest, {0x11}, {current});
    size_t nEnd2 = snmpHandlePacket(reqEndV2.data(), reqEndV2.size(), "public", snap, resp, sizeof(resp));
    TEST_ASSERT_GREATER_THAN(0, nEnd2);
    ParsedResponse prEnd2;
    TEST_ASSERT_TRUE(parseResponse(resp, nEnd2, prEnd2));
    TEST_ASSERT_EQUAL_UINT8(kTagEndOfMibView, prEnd2.vbs[0].valTag);

    // After last OID: v1 returns noSuchName (2)
    auto reqEndV1 = buildRequest({0}, "public", kTagGetNextRequest, {0x12}, {current});
    size_t nEnd1 = snmpHandlePacket(reqEndV1.data(), reqEndV1.size(), "public", snap, resp, sizeof(resp));
    TEST_ASSERT_GREATER_THAN(0, nEnd1);
    ParsedResponse prEnd1;
    TEST_ASSERT_TRUE(parseResponse(resp, nEnd1, prEnd1));
    TEST_ASSERT_EQUAL_INT32(2, prEnd1.errorStatus);
    TEST_ASSERT_EQUAL_INT32(1, prEnd1.errorIndex);
    TEST_ASSERT_EQUAL_UINT8(kTagNull, prEnd1.vbs[0].valTag);
}

static void test_integer_ber_boundaries() {
    const int32_t values[] = {0, 127, 128, -1, -40, -128, -129, 45000};
    const size_t expectedLens[] = {1, 1, 2, 1, 1, 1, 2, 3};
    uint8_t resp[512];

    for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); i++) {
        auto req = buildRequest({1}, "public", kTagGetRequest, {0x20}, {kOidTemp});
        SnmpSnapshot snap = {values[i], 50, true, 1000, 1};
        size_t n = snmpHandlePacket(req.data(), req.size(), "public", snap, resp, sizeof(resp));
        TEST_ASSERT_GREATER_THAN(0, n);
        ParsedResponse pr;
        TEST_ASSERT_TRUE(parseResponse(resp, n, pr));
        TEST_ASSERT_EQUAL_UINT(expectedLens[i], pr.vbs[0].valBytes.size());
        TEST_ASSERT_EQUAL_INT32(values[i], decodeInt({pr.vbs[0].valBytes.data(), pr.vbs[0].valBytes.size(), 0}));
    }
}

static void test_rejects_invalid_packets() {
    SnmpSnapshot snap = {20, 50, true, 30000, 10};
    uint8_t resp[512];

    // Wrong community
    auto badComm = buildRequest({1}, "private", kTagGetRequest, {0x01}, {kOidTemp});
    TEST_ASSERT_EQUAL_UINT(0, snmpHandlePacket(badComm.data(), badComm.size(), "public", snap, resp, sizeof(resp)));

    // Invalid version (SNMPv3 = 3)
    auto badVer3 = buildRequest({3}, "public", kTagGetRequest, {0x01}, {kOidTemp});
    TEST_ASSERT_EQUAL_UINT(0, snmpHandlePacket(badVer3.data(), badVer3.size(), "public", snap, resp, sizeof(resp)));

    // Empty version integer
    auto badVerEmpty = buildRequest({}, "public", kTagGetRequest, {0x01}, {kOidTemp});
    TEST_ASSERT_EQUAL_UINT(0, snmpHandlePacket(badVerEmpty.data(), badVerEmpty.size(), "public", snap, resp, sizeof(resp)));

    // Oversized version integer (5 bytes)
    auto badVerLong = buildRequest({0, 0, 0, 0, 1}, "public", kTagGetRequest, {0x01}, {kOidTemp});
    TEST_ASSERT_EQUAL_UINT(0, snmpHandlePacket(badVerLong.data(), badVerLong.size(), "public", snap, resp, sizeof(resp)));

    // Unsupported SetRequest PDU
    auto setReq = buildRequest({1}, "public", kTagSetRequest, {0x01}, {kOidTemp});
    TEST_ASSERT_EQUAL_UINT(0, snmpHandlePacket(setReq.data(), setReq.size(), "public", snap, resp, sizeof(resp)));

    // Oversized request-id (17 bytes)
    std::vector<uint8_t> bigReqId(17, 0x01);
    auto badReqId = buildRequest({1}, "public", kTagGetRequest, bigReqId, {kOidTemp});
    TEST_ASSERT_EQUAL_UINT(0, snmpHandlePacket(badReqId.data(), badReqId.size(), "public", snap, resp, sizeof(resp)));

    // Malformed non-minimal OID (leading 0x80)
    auto badOid = buildRequest({1}, "public", kTagGetRequest, {0x01}, {{0x2B, 0x80, 0x01}});
    TEST_ASSERT_EQUAL_UINT(0, snmpHandlePacket(badOid.data(), badOid.size(), "public", snap, resp, sizeof(resp)));

    // Truncated packet
    auto validReq = buildRequest({1}, "public", kTagGetRequest, {0x01}, {kOidTemp});
    TEST_ASSERT_EQUAL_UINT(0, snmpHandlePacket(validReq.data(), validReq.size() - 3, "public", snap, resp, sizeof(resp)));

    // Too small response buffer
    TEST_ASSERT_EQUAL_UINT(0, snmpHandlePacket(validReq.data(), validReq.size(), "public", snap, resp, 8));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_v2c_get_all_oids);
    RUN_TEST(test_invalid_sensor_returns_zeros);
    RUN_TEST(test_v2c_unknown_oid_and_v1_no_such_name);
    RUN_TEST(test_v2c_walk_getnext_and_v1_end);
    RUN_TEST(test_integer_ber_boundaries);
    RUN_TEST(test_rejects_invalid_packets);
    return UNITY_END();
}
