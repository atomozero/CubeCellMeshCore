#pragma once
#include <Arduino.h>

/**
 * MeshCore Packet Structure
 * Based on MeshCore protocol specification
 * https://github.com/meshcore-dev/MeshCore
 */

// Maximum sizes
#define MC_MAX_PACKET_SIZE      255
#define MC_MAX_PATH_SIZE        64
#define MC_MAX_PAYLOAD_SIZE     184     // MeshCore MAX_PACKET_PAYLOAD

// Path hash size (bytes, 1-3) for packets this node originates (ADVERT, flood msgs).
// Forwarded packets keep the hash size chosen by their originator.
#ifndef MC_PATH_HASH_SIZE
#define MC_PATH_HASH_SIZE       1
#endif
#define MC_PATH_LEN_EMPTY       ((uint8_t)((MC_PATH_HASH_SIZE - 1) << 6))  // 0 hops + hash-size bits

// Header bit masks and shifts
#define MC_HEADER_ROUTE_MASK    0x03
#define MC_HEADER_ROUTE_SHIFT   0
#define MC_HEADER_TYPE_MASK     0x0F
#define MC_HEADER_TYPE_SHIFT    2
#define MC_HEADER_VER_MASK      0x03
#define MC_HEADER_VER_SHIFT     6

// Route types (2 bits)
#define MC_ROUTE_TRANSPORT_FLOOD    0x00  // Flood with transport codes
#define MC_ROUTE_FLOOD              0x01  // Flood, path built up
#define MC_ROUTE_DIRECT             0x02  // Direct with supplied path
#define MC_ROUTE_TRANSPORT_DIRECT   0x03  // Direct with transport codes

// Payload types (4 bits)
#define MC_PAYLOAD_REQUEST          0x00  // Encrypted request
#define MC_PAYLOAD_RESPONSE         0x01  // Response to request
#define MC_PAYLOAD_PLAIN            0x02  // Plain text message
#define MC_PAYLOAD_ACK              0x03  // Acknowledgment
#define MC_PAYLOAD_ADVERT           0x04  // Node advertisement
#define MC_PAYLOAD_GROUP_TEXT       0x05  // Group text message
#define MC_PAYLOAD_GROUP_DATA       0x06  // Group datagram
#define MC_PAYLOAD_ANON_REQ         0x07  // Anonymous request
#define MC_PAYLOAD_PATH_RETURN      0x08  // Returned path
#define MC_PAYLOAD_PATH_TRACE       0x09  // Path trace with SNR
#define MC_PAYLOAD_MULTIPART        0x0A  // Multipart packet
#define MC_PAYLOAD_CONTROL          0x0B  // Control/discovery
#define MC_PAYLOAD_RAW              0x0F  // Raw custom packet

// Payload versions
#define MC_PAYLOAD_VER_1            0x00  // 1-byte hashes, 2-byte MAC

// Text message types (upper 6 bits of type+attempt byte)
#define TXT_TYPE_PLAIN              0x00  // Plain text message
#define TXT_TYPE_CLI                0x01  // CLI command

// Request types (inside encrypted REQUEST payload)
#define REQ_TYPE_GET_STATUS         0x01  // Get node status/stats
#define REQ_TYPE_KEEP_ALIVE         0x02  // Keep connection alive
#define REQ_TYPE_GET_TELEMETRY      0x03  // Get telemetry data
#define REQ_TYPE_GET_MINMAXAVG      0x04  // Get radio min/max/avg stats
#define REQ_TYPE_GET_ACCESS_LIST    0x05  // Get ACL entries (admin only)
#define REQ_TYPE_GET_NEIGHBOURS     0x06  // Get neighbour list
#define REQ_TYPE_SEND_CLI           0x07  // Send CLI command (admin only)
#define REQ_TYPE_RESET_PATH         0x08  // Reset contact path

// Control packet types (upper nibble of first byte)
#define CTL_TYPE_DISCOVER_REQ       0x80  // Node discovery request
#define CTL_TYPE_DISCOVER_RESP      0x81  // Node discovery response

/**
 * MeshCore Packet Header
 * Single byte encoding route type, payload type, and version
 */
struct MCPacketHeader {
    uint8_t raw;

    // Get route type (bits 0-1)
    inline uint8_t getRouteType() const {
        return (raw >> MC_HEADER_ROUTE_SHIFT) & MC_HEADER_ROUTE_MASK;
    }

    // Get payload type (bits 2-5)
    inline uint8_t getPayloadType() const {
        return (raw >> MC_HEADER_TYPE_SHIFT) & MC_HEADER_TYPE_MASK;
    }

    // Get payload version (bits 6-7)
    inline uint8_t getVersion() const {
        return (raw >> MC_HEADER_VER_SHIFT) & MC_HEADER_VER_MASK;
    }

    // Set header fields
    inline void set(uint8_t route, uint8_t type, uint8_t ver) {
        raw = ((route & MC_HEADER_ROUTE_MASK) << MC_HEADER_ROUTE_SHIFT) |
              ((type & MC_HEADER_TYPE_MASK) << MC_HEADER_TYPE_SHIFT) |
              ((ver & MC_HEADER_VER_MASK) << MC_HEADER_VER_SHIFT);
    }

    // Check if this is a flood packet
    inline bool isFlood() const {
        uint8_t rt = getRouteType();
        return (rt == MC_ROUTE_FLOOD || rt == MC_ROUTE_TRANSPORT_FLOOD);
    }

    // Check if this is a direct routed packet
    inline bool isDirect() const {
        uint8_t rt = getRouteType();
        return (rt == MC_ROUTE_DIRECT || rt == MC_ROUTE_TRANSPORT_DIRECT);
    }
};

/**
 * MeshCore Packet
 * Complete packet structure for sending/receiving
 */
struct MCPacket {
    MCPacketHeader header;
    uint16_t transport_codes[2];    // Region transport codes (4 bytes on wire)
    uint8_t pathLen;                // Raw wire byte: bits 0-5 hop count, bits 6-7 hash size - 1
    uint8_t payloadLen;
    uint8_t path[MC_MAX_PATH_SIZE];
    uint8_t payload[MC_MAX_PAYLOAD_SIZE];

    // Metadata (not transmitted)
    uint32_t rxTime;
    int8_t snr;         // SNR * 4 for 0.25dB resolution
    uint8_t txPriority; // 1 = our own reply to a client: sent first, short fixed delay
    int16_t rssi;

    // Check if packet carries transport codes
    inline bool hasTransportCodes() const {
        uint8_t rt = header.getRouteType();
        return (rt == MC_ROUTE_TRANSPORT_FLOOD || rt == MC_ROUTE_TRANSPORT_DIRECT);
    }

    // --- Path encoding (MeshCore multi-byte path hashes) ---
    // path_len byte: low 6 bits = number of hops, high 2 bits = (hash size - 1).
    // 0x42 = 2 hops of 2-byte hashes = 4 path bytes. Hash size 4 is reserved.
    // TRACE packets store one SNR byte per hop here (high bits always 0).
    static inline uint8_t pathHashSizeOf(uint8_t raw) { return (raw >> 6) + 1; }
    static inline uint8_t pathByteLenOf(uint8_t raw) { return (raw & 63) * ((raw >> 6) + 1); }
    static inline bool isValidPathLen(uint8_t raw) {
        return pathHashSizeOf(raw) != 4 && pathByteLenOf(raw) <= MC_MAX_PATH_SIZE;
    }
    inline uint8_t pathHashSize() const { return pathHashSizeOf(pathLen); }
    inline uint8_t pathHashCount() const { return pathLen & 63; }
    inline uint8_t pathByteLen() const { return pathByteLenOf(pathLen); }
    inline void setPathHashCount(uint8_t n) { pathLen = (pathLen & 0xC0) | (n & 63); }

    // Calculate total packet size for TX
    // Wire format with transport codes:    [header 1B][tc 4B][pathLen 1B][path...][payload...]
    // Wire format without transport codes: [header 1B][pathLen 1B][path...][payload...]
    inline uint16_t getTotalSize() const {
        return 1 + (hasTransportCodes() ? 4 : 0) + 1 + pathByteLen() + payloadLen;
    }

    // Serialize packet to buffer for transmission
    uint16_t serialize(uint8_t* buf, uint16_t maxLen) const {
        if (getTotalSize() > maxLen) return 0;

        uint16_t pos = 0;
        buf[pos++] = header.raw;

        if (hasTransportCodes()) {
            memcpy(&buf[pos], &transport_codes[0], 2); pos += 2;
            memcpy(&buf[pos], &transport_codes[1], 2); pos += 2;
        }

        buf[pos++] = pathLen;

        uint8_t pathBytes = pathByteLen();
        if (pathBytes > 0) {
            memcpy(&buf[pos], path, pathBytes);
            pos += pathBytes;
        }

        if (payloadLen > 0) {
            memcpy(&buf[pos], payload, payloadLen);
            pos += payloadLen;
        }

        return pos;
    }

    // Deserialize packet from received buffer
    bool deserialize(const uint8_t* buf, uint16_t len) {
        if (len < 2) return false;

        uint16_t pos = 0;
        header.raw = buf[pos++];

        // Read transport codes if present
        if (hasTransportCodes()) {
            if (pos + 4 > len) return false;
            memcpy(&transport_codes[0], &buf[pos], 2); pos += 2;
            memcpy(&transport_codes[1], &buf[pos], 2); pos += 2;
        } else {
            transport_codes[0] = 0;
            transport_codes[1] = 0;
        }

        if (pos >= len) return false;
        pathLen = buf[pos++];

        // Validate encoded path length (hop count x hash size <= 64 bytes)
        if (!isValidPathLen(pathLen)) return false;
        uint8_t pathBytes = pathByteLen();
        if (pos + pathBytes > len) return false;

        // Copy path data
        if (pathBytes > 0) {
            memcpy(path, &buf[pos], pathBytes);
            pos += pathBytes;
        }

        // Payload is everything remaining (reject oversize instead of truncating:
        // a truncated packet would be forwarded corrupted)
        uint16_t availablePayload = len - pos;
        if (availablePayload > MC_MAX_PAYLOAD_SIZE) return false;
        payloadLen = availablePayload;

        if (payloadLen > 0) {
            memcpy(payload, &buf[pos], payloadLen);
        }

        return true;
    }

    // Clear packet
    void clear() {
        header.raw = 0;
        transport_codes[0] = 0;
        transport_codes[1] = 0;
        pathLen = 0;
        payloadLen = 0;
        rxTime = 0;
        snr = 0;
        txPriority = 0;
        rssi = 0;
    }
};

