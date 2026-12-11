#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#pragma comment(lib,"Ws2_32.lib")
#pragma comment(lib,"Bcrypt.lib")
#else

#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <unistd.h>
#include <fcntl.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#endif
#include <algorithm>
#include <array>
#include <atomic>
#include <bitset>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <map>
#include <mutex>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace PsoRelay {
    inline std::atomic<bool> ClientReady{ false };
    using Bytes = std::vector<unsigned char>;
    using Key = std::array<unsigned char, 32>;
    using Session = std::array<unsigned char, 16>;
    inline double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
    inline void Require(bool ok, const char* message) { if (!ok)throw std::runtime_error(message); }
    inline void Random(unsigned char* p, size_t n) {
#ifdef _WIN32
        Require(BCryptGenRandom(nullptr, p, static_cast<ULONG>(n), BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0, "CNG random failed");
#else
        Require(RAND_bytes(p, static_cast<int>(n)) == 1, "Random failed");
#endif
    }
    inline std::string Hex(const Key& k) { static const char h[] = "0123456789abcdef";std::string s;for (auto c : k) { s += h[c >> 4];s += h[c & 15]; }return s; }
    inline Key Unhex(const std::string& s) { Require(s.size() == 64, "Invalid key size");Key k{};auto v = [](char c) {if (c >= '0' && c <= '9')return c - '0';if (c >= 'a' && c <= 'f')return c - 'a' + 10;throw std::runtime_error("Invalid hex key");};for (size_t i = 0;i < 32;++i)k[i] = static_cast<unsigned char>((v(s[i * 2]) << 4) | v(s[i * 2 + 1]));return k; }
    inline Key Hmac(const unsigned char* key, size_t keySize, const Bytes& data) {
        Key out{};
#ifdef _WIN32
        BCRYPT_ALG_HANDLE alg{};BCRYPT_HASH_HANDLE hash{};
        Require(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG) >= 0, "HMAC provider failed");
        auto status = BCryptCreateHash(alg, &hash, nullptr, 0, const_cast<PUCHAR>(key), static_cast<ULONG>(keySize), 0);
        if (status >= 0)status = BCryptHashData(hash, const_cast<PUCHAR>(data.data()), static_cast<ULONG>(data.size()), 0);
        if (status >= 0)status = BCryptFinishHash(hash, out.data(), 32, 0);
        if (hash)BCryptDestroyHash(hash);
        BCryptCloseAlgorithmProvider(alg, 0);
        Require(status >= 0, "HMAC failed");
#else
        unsigned int n = 0;Require(HMAC(EVP_sha256(), key, static_cast<int>(keySize), data.data(), data.size(), out.data(), &n) != nullptr && n == 32, "HMAC failed");
#endif
        return out;
    }

    inline Key Derive(const Key& master, const Session& session, unsigned char peer, unsigned char direction) {
        const Bytes input(master.begin(), master.end());const auto prk = Hmac(session.data(), session.size(), input);
        const std::string label = "PSO-native-relay-v1";Bytes info(label.begin(), label.end());info.push_back(peer);info.push_back(direction);info.push_back(1);
        return Hmac(prk.data(), prk.size(), info);
    }
    class Cipher {
#ifdef _WIN32
        BCRYPT_ALG_HANDLE alg{};BCRYPT_KEY_HANDLE handle{};
#else
        Key key{};
#endif
    public:
        explicit Cipher(const Key& k) {
#ifdef _WIN32
            Require(BCryptOpenAlgorithmProvider(&alg, BCRYPT_AES_ALGORITHM, nullptr, 0) >= 0, "AES provider failed");
            auto result = BCryptSetProperty(alg, BCRYPT_CHAINING_MODE, reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(BCRYPT_CHAIN_MODE_GCM)), sizeof(BCRYPT_CHAIN_MODE_GCM), 0);
            if (result >= 0)result = BCryptGenerateSymmetricKey(alg, &handle, nullptr, 0, const_cast<PUCHAR>(k.data()), 32, 0);
            if (result < 0) { BCryptCloseAlgorithmProvider(alg, 0);alg = nullptr;throw std::runtime_error("AES key failed"); }
#else
            key = k;
#endif
        }
        Cipher(const Cipher&) = delete;Cipher& operator=(const Cipher&) = delete;
        ~Cipher() {
#ifdef _WIN32
            if (handle)BCryptDestroyKey(handle);
            if (alg)BCryptCloseAlgorithmProvider(alg, 0);
#else
            OPENSSL_cleanse(key.data(), key.size());
#endif
        }
        bool Crypt(bool encrypt, const Bytes& aad, const std::array<unsigned char, 12>& nonce, const Bytes& in, Bytes& out) {
            if (!encrypt && in.size() < 16)return false;
            const size_t n = encrypt ? in.size() : in.size() - 16;out.assign(n + (encrypt ? 16 : 0), 0);
#ifdef _WIN32
            BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO auth;BCRYPT_INIT_AUTH_MODE_INFO(auth);
            auth.pbNonce = const_cast<PUCHAR>(nonce.data());auth.cbNonce = 12;
            auth.pbAuthData = const_cast<PUCHAR>(aad.data());auth.cbAuthData = static_cast<ULONG>(aad.size());
            auth.pbTag = encrypt ? out.data() + n : const_cast<PUCHAR>(in.data() + n);auth.cbTag = 16;
            ULONG written = 0;
            auto status = encrypt ? BCryptEncrypt(handle, const_cast<PUCHAR>(in.data()), static_cast<ULONG>(n), &auth, nullptr, 0, out.data(), static_cast<ULONG>(n), &written, 0) : BCryptDecrypt(handle, const_cast<PUCHAR>(in.data()), static_cast<ULONG>(n), &auth, nullptr, 0, out.data(), static_cast<ULONG>(n), &written, 0);
            if (status < 0 || written != n) { out.clear();return false; }return true;
#else
            auto* ctx = EVP_CIPHER_CTX_new();if (!ctx)return false;int used = 0, last = 0;
            bool ok = EVP_CipherInit_ex(ctx, EVP_aes_256_gcm(), nullptr, key.data(), nonce.data(), encrypt ? 1 : 0) == 1;
            if (ok)ok = EVP_CipherUpdate(ctx, nullptr, &used, aad.data(), static_cast<int>(aad.size())) == 1;
            if (ok)ok = EVP_CipherUpdate(ctx, out.data(), &used, in.data(), static_cast<int>(n)) == 1;
            if (ok && !encrypt)ok = EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, 16, const_cast<unsigned char*>(in.data() + n)) == 1;
            if (ok)ok = EVP_CipherFinal_ex(ctx, out.data() + used, &last) == 1;
            if (ok && encrypt)ok = EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, 16, out.data() + n) == 1;
            EVP_CIPHER_CTX_free(ctx);if (!ok)out.clear();return ok;
#endif
        }
    };
    inline void SelfTest() {

        Bytes ikm(22, 0x0b), salt, info;for (unsigned char i = 0;i < 13;++i)salt.push_back(i);
        for (unsigned i = 0xf0;i <= 0xf9;++i)info.push_back(static_cast<unsigned char>(i));
        auto prk = Hmac(salt.data(), salt.size(), ikm);
        Require(prk == Unhex("077709362c2e32df0ddc3f0dc47bba6390b6c73bb50f9c3122ec844ad7c2b3e5"), "HKDF extract self-test failed");
        info.push_back(1);Require(Hmac(prk.data(), prk.size(), info) == Unhex("3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf"), "HKDF expand self-test failed");
        Key zero{};Cipher cipher(zero);Bytes encrypted, decrypted;std::array<unsigned char, 12> nonce{};
        const auto expected = Unhex("cea7403d4d606b6e074ec5d3baf39d18d0d1c8a799996bf0265b98b5d48ab919");
        Require(cipher.Crypt(true, {}, nonce, Bytes(16, 0), encrypted) && encrypted == Bytes(expected.begin(), expected.end()), "AES-256-GCM known-answer self-test failed");
        Require(cipher.Crypt(false, {}, nonce, encrypted, decrypted) && decrypted == Bytes(16, 0), "AES-GCM decrypt self-test failed");
        encrypted.back() ^= 1;Require(!cipher.Crypt(false, {}, nonce, encrypted, decrypted), "AES-GCM tamper self-test failed");
    }
    struct ReceiveState { std::unique_ptr<Cipher> cipher;uint64_t high = 0;std::bitset<256> seen; };
    class Channel {
        Key master;unsigned char peer, direction;Session session{};uint64_t counter = 0;
        std::unique_ptr<Cipher> sender;std::map<Session, ReceiveState> receivers;
    public:
        Channel(const Key& k, unsigned char p, unsigned char d) :master(k), peer(p), direction(d) { Random(session.data(), session.size());sender = std::make_unique<Cipher>(Derive(master, session, peer, direction)); }
        Bytes Encode(const Bytes& payload) {
            Require(counter != UINT64_MAX, "Counter exhausted");++counter;
            Bytes header = { 'P','S','N','1',peer,direction };header.insert(header.end(), session.begin(), session.end());
            for (int i = 7;i >= 0;--i)header.push_back(static_cast<unsigned char>(counter >> (i * 8)));
            std::array<unsigned char, 12> nonce{};std::copy(header.end() - 8, header.end(), nonce.begin() + 4);
            Bytes encrypted;Require(sender->Crypt(true, header, nonce, payload, encrypted), "Encryption failed");header.insert(header.end(), encrypted.begin(), encrypted.end());return header;
        }
        bool Decode(const Bytes& packet, Bytes& payload) {
            if (packet.size() < 47 || packet.size() > 60100 || std::memcmp(packet.data(), "PSN1", 4) || packet[4] != peer || packet[5] > 1 || packet[5] == direction)return false;
            Session s{};std::copy(packet.begin() + 6, packet.begin() + 22, s.begin());uint64_t seq = 0;for (size_t i = 22;i < 30;++i)seq = (seq << 8) | packet[i];if (!seq)return false;
            auto it = receivers.find(s);ReceiveState fresh;ReceiveState* state{};
            if (it == receivers.end()) { if (receivers.size() >= 16)return false;fresh.cipher = std::make_unique<Cipher>(Derive(master, s, peer, packet[5]));state = &fresh; }
            else state = &it->second;
            if (seq <= state->high && (state->high - seq >= 256 || state->seen.test(static_cast<size_t>(state->high - seq))))return false;
            Bytes aad(packet.begin(), packet.begin() + 30), ciphertext(packet.begin() + 30, packet.end());std::array<unsigned char, 12> nonce{};std::copy(aad.end() - 8, aad.end(), nonce.begin() + 4);
            if (!state->cipher->Crypt(false, aad, nonce, ciphertext, payload))return false;
            if (seq > state->high) { state->seen <<= static_cast<size_t>(std::min<uint64_t>(256, seq - state->high));state->high = seq;state->seen.set(0); }
            else state->seen.set(static_cast<size_t>(state->high - seq));
            if (it == receivers.end()) receivers.emplace(s, std::move(fresh));
            return true;
        }
    };
#ifdef _WIN32
    using Socket = SOCKET;constexpr Socket Invalid = INVALID_SOCKET;
    inline void Close(Socket s) { if (s != Invalid)closesocket(s); }
#else
    using Socket = int;constexpr Socket Invalid = -1;
    inline void Close(Socket s) { if (s != Invalid)::close(s); }
#endif
    struct SocketGuard { Socket s = Invalid;~SocketGuard() { Close(s); }SocketGuard() = default;SocketGuard(const SocketGuard&) = delete; };
    inline sockaddr_in Address(const std::string& ip, int port) { sockaddr_in a{};a.sin_family = AF_INET;a.sin_port = htons(static_cast<unsigned short>(port));Require(inet_pton(AF_INET, ip.c_str(), &a.sin_addr) == 1, "Invalid relay IPv4");return a; }
    inline Socket Open(const sockaddr_in* bindTo, const sockaddr_in* connectTo = nullptr) {
        Socket s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);Require(s != Invalid, "UDP socket failed");

#ifdef _WIN32
        if (bindTo) { BOOL exclusive = TRUE;if (setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&exclusive), sizeof(exclusive)) != 0) { Close(s);throw std::runtime_error("Exclusive UDP bind setup failed"); } }
#endif
        if (bindTo && bind(s, reinterpret_cast<const sockaddr*>(bindTo), sizeof(*bindTo)) != 0) { Close(s);throw std::runtime_error("UDP bind failed; port in use"); }
        if (connectTo && connect(s, reinterpret_cast<const sockaddr*>(connectTo), sizeof(*connectTo)) != 0) { Close(s);throw std::runtime_error("UDP connect failed"); }
#ifdef _WIN32
        u_long one = 1;if (ioctlsocket(s, FIONBIO, &one) != 0) { Close(s);throw std::runtime_error("UDP nonblocking failed"); }
#else
        if (fcntl(s, F_SETFL, O_NONBLOCK) != 0) { Close(s);throw std::runtime_error("UDP nonblocking failed"); }
#endif
        int buffer = 1024 * 1024;setsockopt(s, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&buffer), sizeof(buffer));return s;
    }
    inline void Send(Socket s, const Bytes& b, const sockaddr_in* address = nullptr) { if (address)sendto(s, reinterpret_cast<const char*>(b.data()), static_cast<int>(b.size()), 0, reinterpret_cast<const sockaddr*>(address), sizeof(*address));else send(s, reinterpret_cast<const char*>(b.data()), static_cast<int>(b.size()), 0); }
    inline bool Receive(Socket s, Bytes& b, sockaddr_in& a) {
        unsigned char raw[65535];
#ifdef _WIN32
        int n = sizeof(a);
#else
        socklen_t n = sizeof(a);
#endif
        int count = static_cast<int>(recvfrom(s, reinterpret_cast<char*>(raw), sizeof(raw), 0, reinterpret_cast<sockaddr*>(&a), &n));if (count < 0)return false;b.assign(raw, raw + count);return true;
    }
    struct Budget { double at = Now(), bytes = 2000000, packets = 2000;bool Allow(size_t n) { double now = Now(), d = now - at;at = now;bytes = std::min(2000000., bytes + d * 2000000);packets = std::min(2000., packets + d * 2000);if (bytes < n || packets < 1)return false;bytes -= n;--packets;return true; } };
    inline std::filesystem::path ExeDirectory() {
#ifdef _WIN32
        wchar_t path[32768]{};auto n = GetModuleFileNameW(nullptr, path, 32768);Require(n && n < 32768, "Executable path failed");return std::filesystem::path(path).parent_path();
#else
        return std::filesystem::current_path();
#endif
    }
    inline void Put64(Bytes& b, uint64_t n) { for (int i = 7;i >= 0;--i)b.push_back(static_cast<unsigned char>(n >> (i * 8))); }
    inline uint64_t Get64(const Bytes& b, size_t at) { uint64_t n = 0;for (size_t i = at;i < at + 8;++i)n = (n << 8) | b[i];return n; }
    struct WsaScope {
#ifdef _WIN32
        WSADATA data{};WsaScope() { Require(WSAStartup(MAKEWORD(2, 2), &data) == 0, "WSAStartup failed"); }~WsaScope() { WSACleanup(); }
#endif
    };
    inline std::mutex diagnosticMutex;
    inline std::map<std::string, std::string> diagnostics;
    inline void Diagnostic(const std::string& name, std::string value) {
        for (auto& c : value)if (static_cast<unsigned char>(c) < 32 || c == '=')c = '_';
        if (value.size() > 160)value.resize(160);
        std::lock_guard<std::mutex> lock(diagnosticMutex);diagnostics[name] = std::move(value);
    }
    inline constexpr int GuestPort = 17777, RelayPort = 27020, MaxPeers = 128;
    inline constexpr const char* RelayAddress = "46.203.182.27";
    struct Credentials { int id = 0;Key key{}; };
    struct AutoStatus { std::string state = "STARTING";double rtt = -1;uint64_t received = 0, sent = 0, probesSent = 0, probesReceived = 0;unsigned peers = 0; };
    inline void WriteStatus(const std::filesystem::path& path, const AutoStatus& s) {
        std::ofstream out(path, std::ios::trunc);out << "State=" << s.state << "\nFullRelayRTT_ms=" << s.rtt << "\nBytesReceived=" << s.received << "\nBytesSent=" << s.sent << "\nProbesSent=" << s.probesSent << "\nProbesReceived=" << s.probesReceived << "\nRegisteredPeers=" << s.peers << "\nProtocol=relay-auto-v1\n";
        std::lock_guard<std::mutex> lock(diagnosticMutex);for (const auto& item : diagnostics)out << item.first << "=" << item.second << "\n";
    }
    class Hub {
        struct Peer {
            std::string capability, room;Credentials credentials;std::unique_ptr<Channel> channel;
            sockaddr_in endpoint{};double seen = 0, lease = 0;Budget budget;
            uint64_t hosting = 0, joined = 0, targetRoom = 0;int port = 0, target = 0;
        };
        std::mutex mutex;std::map<int, Peer> peers;std::map<std::string, int> capabilities;
        uint64_t epoch = 0;AutoStatus status;
        void CloseLocked(Peer& host) {
            if (host.hosting)for (auto& pair : peers)if (pair.second.target == host.credentials.id && pair.second.targetRoom == host.hosting) { pair.second.target = 0;pair.second.joined = 0;pair.second.targetRoom = 0; }
            host.hosting = 0;host.port = 0;host.room.clear();
        }
        void PruneLocked(double now) {
            for (auto it = peers.begin();it != peers.end();) { if (now >= it->second.lease) { CloseLocked(it->second);capabilities.erase(it->second.capability);it = peers.erase(it); } else ++it; }
        }
    public:
        Credentials Ensure(const std::string& capability, double now = Now()) {
            std::lock_guard<std::mutex> lock(mutex);PruneLocked(now);
            auto found = capabilities.find(capability);if (found != capabilities.end()) { auto& p = peers.at(found->second);p.lease = now + 150;return p.credentials; }
            int id = 1;while (id <= MaxPeers && peers.count(id))++id;Require(id <= MaxPeers, "relay_peer_capacity_reached");
            Peer p;p.capability = capability;p.credentials.id = id;Random(p.credentials.key.data(), 32);
            p.channel = std::make_unique<Channel>(p.credentials.key, static_cast<unsigned char>(id), 1);p.lease = now + 150;
            auto result = p.credentials;peers.emplace(id, std::move(p));capabilities.emplace(capability, id);return result;
        }
        bool OpenRoom(const std::string& capability, const std::string& room, int port) {
            std::lock_guard<std::mutex> lock(mutex);auto c = capabilities.find(capability);if (c == capabilities.end())return false;
            auto& p = peers.at(c->second);if (p.lease <= Now() || p.hosting)return false;
            p.joined = 0;p.target = 0;p.targetRoom = 0;p.hosting = ++epoch;p.port = port;p.room = room;return true;
        }
        void CloseRoom(const std::string& capability, const std::string& room) {
            std::lock_guard<std::mutex> lock(mutex);auto c = capabilities.find(capability);if (c == capabilities.end())return;
            auto& p = peers.at(c->second);if (p.room == room)CloseLocked(p);
        }
        bool Join(const std::string& guest, const std::string& host, const std::string& room) {
            std::lock_guard<std::mutex> lock(mutex);auto g = capabilities.find(guest), h = capabilities.find(host);
            if (g == capabilities.end() || h == capabilities.end() || g->second == h->second)return false;
            auto& gp = peers.at(g->second);auto& hp = peers.at(h->second);
            if (gp.lease <= Now() || hp.lease <= Now() || gp.hosting || !hp.hosting || hp.room != room)return false;
            gp.target = h->second;gp.targetRoom = hp.hosting;gp.joined = ++epoch;return true;
        }
        void Tick() { std::lock_guard<std::mutex> lock(mutex);PruneLocked(Now()); }
        AutoStatus Snapshot() { std::lock_guard<std::mutex> lock(mutex);auto s = status;s.state = "LISTENING";s.peers = static_cast<unsigned>(peers.size());return s; }
        void Handle(const Bytes& wire, const sockaddr_in& source, const std::function<void(const Bytes&, const sockaddr_in&)>& sendPacket) {
            if (wire.size() < 47)return;
            std::lock_guard<std::mutex> lock(mutex);auto it = peers.find(wire[4]);if (it == peers.end())return;
            auto& p = it->second;const auto now = Now();if (now >= p.lease || !p.budget.Allow(wire.size()))return;
            Bytes data;if (!p.channel->Decode(wire, data) || data.empty())return;p.endpoint = source;p.seen = now;
            auto deliver = [&](Peer& destination, const Bytes& payload) {if (destination.seen > 0 && now - destination.seen < 15 && now < destination.lease)sendPacket(destination.channel->Encode(payload), destination.endpoint);};
            if (data == Bytes{ 'H' }) {
                Bytes ack{ 'A' };Put64(ack, p.hosting);ack.push_back(static_cast<unsigned char>(p.port >> 8));ack.push_back(static_cast<unsigned char>(p.port));Put64(ack, p.joined);ack.push_back(static_cast<unsigned char>(p.target));deliver(p, ack);return;
            }
            if (data[0] == 'G' && data.size() >= 9 && p.target && p.joined && Get64(data, 1) == p.joined) {
                auto h = peers.find(p.target);if (h == peers.end() || h->second.hosting != p.targetRoom)return;
                Bytes out{ 'D',static_cast<unsigned char>(p.credentials.id) };Put64(out, p.targetRoom);out.insert(out.end(), data.begin() + 1, data.end());deliver(h->second, out);status.received += data.size() - 9;status.sent += data.size() - 9;
            }
            else if (data[0] == 'R' && data.size() >= 10 && p.hosting) {
                auto g = peers.find(data[1]);if (g == peers.end() || g->second.target != p.credentials.id || g->second.targetRoom != p.hosting || g->second.joined != Get64(data, 2))return;
                Bytes out{ 'G' };out.insert(out.end(), data.begin() + 2, data.end());deliver(g->second, out);status.received += data.size() - 10;status.sent += data.size() - 10;
            }
            else if (data[0] == 'P' && data.size() == 17 && p.target && p.joined && Get64(data, 1) == p.joined) {
                auto h = peers.find(p.target);if (h == peers.end() || h->second.hosting != p.targetRoom)return;data.push_back(static_cast<unsigned char>(p.credentials.id));Put64(data, p.targetRoom);deliver(h->second, data);
            }
            else if (data[0] == 'Q' && data.size() == 26 && p.hosting && Get64(data, 18) == p.hosting) {
                auto g = peers.find(data[17]);if (g == peers.end() || g->second.target != p.credentials.id || g->second.targetRoom != p.hosting || g->second.joined != Get64(data, 1))return;data.resize(17);deliver(g->second, data);
            }
        }
    };
    inline void RunServer(Hub& hub, std::atomic<bool>& stop, const std::function<void(const AutoStatus&)>& report, int port = RelayPort) {
        [[maybe_unused]] WsaScope wsa;SelfTest();SocketGuard network;auto bindAddress = Address("0.0.0.0", port);network.s = Open(&bindAddress);double next = 0;
        while (!stop.load()) {
            fd_set read;FD_ZERO(&read);FD_SET(network.s, &read);timeval timeout{};timeout.tv_usec = 50000;
            Require(select(static_cast<int>(network.s + 1), &read, nullptr, nullptr, &timeout) >= 0, "Relay select failed");
            if (FD_ISSET(network.s, &read)) { Bytes data;sockaddr_in source{};if (Receive(network.s, data, source))hub.Handle(data, source, [&](const Bytes& b, const sockaddr_in& a) {Send(network.s, b, &a);}); }
            if (Now() >= next) { hub.Tick();report(hub.Snapshot());next = Now() + 3; }
        }
    }
    class ServerRuntime {
        std::atomic<bool> stop{ false };std::thread worker;
    public:
        ~ServerRuntime() { stop = true;if (worker.joinable())worker.join(); }
        void Start(Hub& hub, const std::filesystem::path& file) { worker = std::thread([this, &hub, file] {try { RunServer(hub, stop, [&](const AutoStatus& s) {WriteStatus(file, s);}); } catch (const std::exception& e) { AutoStatus s;s.state = std::string("ERROR: ") + e.what();WriteStatus(file, s); }}); }
    };
    struct Bridge { Socket socket = Invalid;uint64_t epoch = 0;double seen = 0; };
    inline void RunClient(const Credentials& credentials, std::atomic<bool>& stop, const std::function<void(const AutoStatus&)>& report, const std::string& server = RelayAddress, int relayPort = RelayPort, int guestPort = GuestPort) {
        [[maybe_unused]] WsaScope wsa;SelfTest();Channel channel(credentials.key, static_cast<unsigned char>(credentials.id), 0);
        const auto relay = Address(server, relayPort), local = Address("127.0.0.1", guestPort), ephemeral = Address("127.0.0.1", 0);
        SocketGuard network, game;network.s = Open(nullptr, &relay);game.s = Open(&local);
        std::map<int, Bridge> bridges;struct Cleanup { std::map<int, Bridge>& all;~Cleanup() { for (auto& b : all)Close(b.second.socket); } } cleanup{ bridges };
        uint64_t hosting = 0, joined = 0;int hostPort = 0;double ack = 0, nextHello = 0, nextProbe = 0, nextReport = 0, lastReply = 0, lastGame = 0;uint64_t sequence = 0;std::map<uint64_t, double> probes;
        sockaddr_in gameClient{};bool hasClient = false;AutoStatus status;
        auto transmit = [&](const Bytes& b) {Send(network.s, channel.Encode(b));};
        auto clearBridges = [&] {for (auto& b : bridges)Close(b.second.socket);bridges.clear();};
        while (!stop.load()) {
            double now = Now();if (now >= nextHello) { transmit(Bytes{ 'H' });nextHello = now + 1; }
            if (joined && now >= nextProbe) { Bytes ping{ 'P' };Put64(ping, joined);Put64(ping, ++sequence);probes[sequence] = now;transmit(ping);++status.probesSent;nextProbe = now + 3; }
            for (auto it = probes.begin();it != probes.end();)if (now - it->second > 10)it = probes.erase(it);else ++it;
            for (auto it = bridges.begin();it != bridges.end();)if (now - it->second.seen > 60) { Close(it->second.socket);it = bridges.erase(it); }
            else ++it;
            fd_set read;FD_ZERO(&read);Socket maximum = network.s;FD_SET(network.s, &read);FD_SET(game.s, &read);maximum = std::max(maximum, game.s);
            for (const auto& b : bridges) { FD_SET(b.second.socket, &read);maximum = std::max(maximum, b.second.socket); }
            timeval timeout{};timeout.tv_usec = 20000;Require(select(static_cast<int>(maximum + 1), &read, nullptr, nullptr, &timeout) >= 0, "Client select failed");
            if (FD_ISSET(game.s, &read)) {
                Bytes packet;sockaddr_in source{};if (Receive(game.s, packet, source) && packet.size() <= 60000 && joined) {
                    if (!hasClient || (source.sin_port == gameClient.sin_port && source.sin_addr.s_addr == gameClient.sin_addr.s_addr) || now - lastGame > 120) { gameClient = source;hasClient = true;lastGame = now;Bytes out{ 'G' };Put64(out, joined);out.insert(out.end(), packet.begin(), packet.end());transmit(out);status.sent += packet.size(); }
                }
            }

            for (auto& b : bridges)if (FD_ISSET(b.second.socket, &read)) {
                Bytes packet;sockaddr_in source{};if (Receive(b.second.socket, packet, source) && packet.size() <= 60000) { Bytes out{ 'R',static_cast<unsigned char>(b.first) };Put64(out, b.second.epoch);out.insert(out.end(), packet.begin(), packet.end());transmit(out);status.sent += packet.size();b.second.seen = now; }
            }
            if (FD_ISSET(network.s, &read)) {
                Bytes wire, data;sockaddr_in source{};if (Receive(network.s, wire, source) && channel.Decode(wire, data) && !data.empty()) {
                    if (data[0] == 'A' && data.size() == 20) {
                        const auto newHosting = Get64(data, 1), newJoined = Get64(data, 11);const int newPort = (data[9] << 8) | data[10];
                        if (newHosting != hosting || newPort != hostPort)clearBridges();
                        if (newJoined != joined) { hasClient = false;probes.clear();status.rtt = -1;nextProbe = 0; }
                        hosting = newHosting;joined = newJoined;hostPort = newPort;ack = now;
                    }
                    else if (data[0] == 'D' && data.size() >= 18 && hosting && Get64(data, 2) == hosting && hostPort >= 7777 && hostPort <= 7876) {
                        int guest = data[1];auto it = bridges.find(guest);
                        if (it != bridges.end() && it->second.epoch != Get64(data, 10)) { Close(it->second.socket);bridges.erase(it);it = bridges.end(); }
                        if (it == bridges.end() && bridges.size() < 43) { auto target = Address("127.0.0.1", hostPort);Bridge bridge;bridge.socket = Open(&ephemeral, &target);bridge.epoch = Get64(data, 10);bridge.seen = now;it = bridges.emplace(guest, bridge).first; }
                        if (it != bridges.end()) { Bytes packet(data.begin() + 18, data.end());Send(it->second.socket, packet);it->second.seen = now;status.received += packet.size(); }
                    }
                    else if (data[0] == 'G' && data.size() >= 9 && joined && Get64(data, 1) == joined && hasClient) { Bytes packet(data.begin() + 9, data.end());Send(game.s, packet, &gameClient);status.received += packet.size(); }
                    else if (data[0] == 'P' && data.size() == 26 && hosting && Get64(data, 18) == hosting) { data[0] = 'Q';transmit(data); }
                    else if (data[0] == 'Q' && data.size() == 17 && joined && Get64(data, 1) == joined) { auto it = probes.find(Get64(data, 9));if (it != probes.end()) { status.rtt = (Now() - it->second) * 1000;lastReply = now;probes.erase(it);++status.probesReceived; } }
                }
            }
            if (now >= nextReport) { status.state = ack > 0 && now - ack < 10 ? "RELAY_OK" : "NO_RELAY_ACK";if (now - lastReply > 10)status.rtt = -1;report(status);nextReport = now + 3; }
        }
        status.state = "STOPPED";report(status);
    }
    class ClientRuntime {
        std::atomic<bool> stop{ false }, running{ false };std::thread worker;Credentials credentials;std::string serverAddress;
    public:
        ClientRuntime() = default;ClientRuntime(const ClientRuntime&) = delete;
        ~ClientRuntime() { Stop(); }
        void Stop() { stop = true;if (worker.joinable())worker.join();ClientReady = false; }
        bool Configure(const Credentials& c, const std::filesystem::path& file, const std::string& server = RelayAddress) {
            if (worker.joinable() && running.load() && c.id == credentials.id && c.key == credentials.key && server == serverAddress)return true;
            Stop();stop = false;running = true;credentials = c;serverAddress = server;
            try { worker = std::thread([this, c, file, server] {auto report = [&](const AutoStatus& s) {ClientReady.store(s.state == "RELAY_OK");WriteStatus(file, s);};try { RunClient(c, stop, report, server); } catch (const std::exception& e) { AutoStatus s;s.state = std::string("ERROR: ") + e.what();report(s); }running = false;});return true; }
            catch (...) { running = false;return false; }
        }
    };
}
