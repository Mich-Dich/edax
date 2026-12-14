// The same assets in C++: files with a header (an id, the kind, the name, dependencies by id and
// path) and named chunks, written atomically; a registry that scans the root, loads by path,
// shares loaded assets and resolves references through a cache.
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <unordered_map>
#include <vector>
namespace fs = std::filesystem;
struct mesh { std::vector<float> vertices; std::vector<uint32_t> indices; };
struct material { std::string name; float r, g, b, roughness; };
struct prop { std::string shape, look; float scale; };   // references by content path

struct writer {
    std::vector<uint8_t> out;
    void bytes(const void* p, size_t n) { auto* b = static_cast<const uint8_t*>(p); out.insert(out.end(), b, b + n); }
    void u32(uint32_t v) { bytes(&v, 4); }
    void str(const std::string& s) { u32(uint32_t(s.size())); bytes(s.data(), s.size()); }
    template<class T> void chunk(const char* name, const std::vector<T>& v) { str(name); u32(uint32_t(v.size() * sizeof(T))); bytes(v.data(), v.size() * sizeof(T)); }
    void chunk(const char* name, const void* p, size_t n) { str(name); u32(uint32_t(n)); bytes(p, n); }
};
struct reader {
    const uint8_t* p; const uint8_t* end;
    uint32_t u32() { uint32_t v; std::memcpy(&v, p, 4); p += 4; return v; }
    std::string str() { uint32_t n = u32(); std::string s(reinterpret_cast<const char*>(p), n); p += n; return s; }
};
struct file {
    std::string kind, name; std::vector<std::pair<std::string, std::string>> deps; std::unordered_map<std::string, std::pair<const uint8_t*, size_t>> chunks; std::vector<uint8_t> data;
    static file parse(std::vector<uint8_t> bytes) {
        file f; f.data = std::move(bytes); reader r{f.data.data(), f.data.data() + f.data.size()};
        if (std::memcmp(r.p, "EDAXASET", 8) != 0) throw std::runtime_error("not an asset"); r.p += 8 + 16;   // magic, id
        f.kind = r.str(); f.name = r.str(); uint32_t nd = r.u32(); for (uint32_t i = 0; i < nd; ++i) { std::string id = r.str(); f.deps.push_back({id, r.str()}); }
        uint32_t nc = r.u32(); for (uint32_t i = 0; i < nc; ++i) { std::string name = r.str(); uint32_t n = r.u32(); f.chunks[name] = {r.p, n}; r.p += n; }
        return f; }
};
static std::vector<uint8_t> read_all(const fs::path& p) { std::ifstream in(p, std::ios::binary); return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), {}); }
static void write_atomic(const fs::path& p, const std::vector<uint8_t>& bytes) {
    fs::create_directories(p.parent_path()); fs::path tmp = p; tmp += ".tmp";
    { std::ofstream out(tmp, std::ios::binary); out.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size())); }
    fs::rename(tmp, p); }
static std::vector<uint8_t> container(const char* kind, const std::string& name, const std::vector<std::pair<std::string, std::string>>& deps, const writer& chunks, uint32_t chunk_count, std::mt19937_64& ids) {
    writer w; w.bytes("EDAXASET", 8); uint64_t id[2] = {ids(), ids()}; w.bytes(id, 16); w.str(kind); w.str(name);
    w.u32(uint32_t(deps.size())); for (auto& d : deps) { w.str(d.first); w.str(d.second); } w.u32(chunk_count); w.bytes(chunks.out.data(), chunks.out.size()); return w.out; }

struct registry {
    fs::path root; std::unordered_map<std::string, fs::path> files;
    std::unordered_map<std::string, std::shared_ptr<mesh>> meshes; std::unordered_map<std::string, std::shared_ptr<material>> materials; std::unordered_map<std::string, std::shared_ptr<prop>> props;
    explicit registry(fs::path r) : root(std::move(r)) { for (auto& e : fs::recursive_directory_iterator(root)) if (e.is_regular_file()) files[fs::relative(e.path(), root).string()] = e.path(); }
    file open(const std::string& path) { auto it = files.find(path); if (it == files.end()) throw std::runtime_error("not found"); return file::parse(read_all(it->second)); }
    std::shared_ptr<mesh> load_mesh(const std::string& path) {
        if (auto it = meshes.find(path); it != meshes.end()) return it->second;
        file f = open(path); auto m = std::make_shared<mesh>(); auto [vp, vn] = f.chunks.at("vertices"); auto [ip, in] = f.chunks.at("indices");
        m->vertices.resize(vn / 4); std::memcpy(m->vertices.data(), vp, vn); m->indices.resize(in / 4); std::memcpy(m->indices.data(), ip, in); return meshes[path] = m; }
    std::shared_ptr<material> load_material(const std::string& path) {
        if (auto it = materials.find(path); it != materials.end()) return it->second;
        file f = open(path); auto c = std::make_shared<material>(); auto [np, nn] = f.chunks.at("name"); c->name.assign(reinterpret_cast<const char*>(np), nn);
        auto [vp, vn] = f.chunks.at("values"); float v[4]; std::memcpy(v, vp, 16); c->r = v[0]; c->g = v[1]; c->b = v[2]; c->roughness = v[3]; return materials[path] = c; }
    std::shared_ptr<prop> load_prop(const std::string& path) {
        if (auto it = props.find(path); it != props.end()) return it->second;
        file f = open(path); auto p = std::make_shared<prop>(); p->shape = f.deps.at(0).second; p->look = f.deps.at(1).second;
        auto [sp, sn] = f.chunks.at("scale"); std::memcpy(&p->scale, sp, 4); return props[path] = p; }
};
int main() {
    fs::path root = fs::temp_directory_path() / ("cpp-bench-assets-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::mt19937_64 ids(42); uint32_t seed = 12345;
    for (uint32_t i = 0; i < 300; ++i) {
        mesh m; for (int k = 0; k < 3000; ++k) { seed = seed * 1664525u + 1013904223u; m.vertices.push_back(float(seed >> 8) / 16777216.0f); m.indices.push_back((seed >> 8) % 1000); }
        std::string mp = "meshes/m" + std::to_string(i) + ".bmesh", cp = "materials/c" + std::to_string(i) + ".bmat", pp = "props/p" + std::to_string(i) + ".bprop";
        writer mc; mc.chunk("vertices", m.vertices); mc.chunk("indices", m.indices); write_atomic(root / mp, container("bench.mesh", "m" + std::to_string(i), {}, mc, 2, ids));
        float k = float(i); float v[4] = {k / 300.0f, 1.0f - k / 300.0f, 0.5f, std::fmod(k, 10.0f) / 10.0f}; std::string name = "material " + std::to_string(i);
        writer cc; cc.chunk("name", name.data(), name.size()); cc.chunk("values", v, 16); write_atomic(root / cp, container("bench.material", "c" + std::to_string(i), {}, cc, 2, ids));
        float scale = 1.0f + k * 0.01f; writer pc; pc.chunk("scale", &scale, 4);
        write_atomic(root / pp, container("bench.prop", "p" + std::to_string(i), {{"mesh-id", mp}, {"material-id", cp}}, pc, 1, ids));
    }
    double sum = 0.0; uint64_t indices = 0;
    for (int round = 0; round < 5; ++round) {
        registry assets(root);
        for (uint32_t i = 0; i < 300; ++i) {
            auto p = assets.load_prop("props/p" + std::to_string(i) + ".bprop"); auto m = assets.load_mesh(p->shape); auto c = assets.load_material(p->look);
            float total = 0.0f; for (float v : m->vertices) total += v; for (uint32_t x : m->indices) indices += x;
            sum += double(total * p->scale + c->r + c->g + c->roughness) + double(c->name.size());
        }
    }
    fs::remove_all(root);
    std::printf("%lld %llu\n", (long long)(sum * 1000.0), (unsigned long long)indices);
}
