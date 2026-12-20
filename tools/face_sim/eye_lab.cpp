// Eye shape lab: renders eye parameter sets straight through face_shapes,
// without the engine, so shapes can be tuned quickly.
//
//   eye_lab out.bin "<spec>" ["<spec>" ...]
//
// A spec is comma-separated key=value pairs (design units, 40 = full eye):
//   ox oy h w st sb rt rb bend fold shine   eye shape (slopes as fractions)
//   yaw pitch                               head pose in degrees
//   open                                    eyelid 0..1
//   mouth                                   MouthShape index, -1 = none
// A value written as a:b:n sweeps n frames from a to b. Each frame is
// labelled with its spec in out.bin.labels, so
//   render.py out.bin out --labeled
// gives a captioned contact sheet.

#include "pipo/face_pose.hpp"
#include "pipo/face_raster.hpp"
#include "pipo/face_shapes.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace pipo;

namespace {

int g_max_points = 0;  // largest eye outline seen, vs Path::kMaxPoints

const char* const kKeys[] = {"ox", "oy", "h", "w", "st", "sb", "rt", "rb", "bend", "fold", "shine",
                             "yaw", "pitch", "open", "mouth"};
constexpr int kNumKeys = sizeof(kKeys) / sizeof(kKeys[0]);

struct Params {
  float v[kNumKeys] = {0, 0, 40, 40, 0, 0, 8, 8, 0, 0, 0, 0, 0, 1, 0};
};

int key_index(const std::string& k) {
  for (int i = 0; i < kNumKeys; ++i) {
    if (k == kKeys[i]) return i;
  }
  std::fprintf(stderr, "unknown key %s\n", k.c_str());
  std::exit(1);
}

// Same layout and scaling as the engine with default settings.
void render(const Params& p, uint8_t* buf) {
  std::memset(buf, 0, 1024);
  Canvas canvas;
  canvas.bind(buf, 128, 64);
  Path path;
  Projector proj;
  HeadPose pose;
  pose.yaw = p.v[11];
  pose.pitch = p.v[12];
  proj.setup(pose, 64.0f, 32.0f);

  const float sx = 36 / 40.0f, sy = 36 / 40.0f, open = p.v[13];
  EyeShape s;
  for (int i = 0; i < kEyeParams; ++i) s.p[i] = p.v[i];
  s.p[kW] *= sx;
  s.p[kH] = std::max(1.0f, s.p[kH] * sy * open);
  s.p[kOx] *= sx;
  s.p[kOy] *= sy;
  s.p[kRt] *= sx;
  s.p[kRb] *= sx;
  s.p[kBend] *= sy;
  s.p[kFold] *= sx;
  s.p[kShine] *= sy * open;

  const bool rim = pose.yaw != 0.0f || pose.pitch != 0.0f;
  const float eye_cx[2] = {-23.0f, 23.0f};
  for (int e = 0; e < 2; ++e) {
    EyeShape m = s;
    if (e == 1) {
      m.p[kSt] = -m.p[kSt];
      m.p[kSb] = -m.p[kSb];
      m.p[kOx] = -m.p[kOx];
      m.p[kFold] = -m.p[kFold];
    }
    if (rim) {
      for (float z : {-8.4f, -4.2f}) {
        build_eye(path, m, eye_cx[e], 0.0f);
        proj.project_path(path, z);
        canvas.fill(path, Fill::kDither50);
      }
    }
    build_eye(path, m, eye_cx[e], 0.0f);
    g_max_points = std::max(g_max_points, path.n);
    proj.project_path(path);
    canvas.fill(path, Fill::kSolid);
    build_eye_shine(path, m, eye_cx[e], 0.0f);
    if (path.nc) {
      proj.project_path(path);
      canvas.fill(path, Fill::kClear);
    }
  }
  const int mouth = static_cast<int>(p.v[14]);
  if (mouth >= 0) {
    const float ay = p.v[2] * sy * 0.5f + std::max(0.0f, -s.p[kBend]) + 4.0f;
    build_mouth(path, mouth, 20.0f, 0.0f, 0.0f, ay);
    proj.project_path(path);
    canvas.fill(path, Fill::kSolid);
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::fprintf(stderr, "usage: %s out.bin \"key=val,...\" [...]\n", argv[0]);
    return 1;
  }
  FILE* out = std::fopen(argv[1], "wb");
  FILE* labels = std::fopen((std::string(argv[1]) + ".labels").c_str(), "w");
  if (!out || !labels) return 1;

  int frame = 0;
  uint8_t buf[1024];
  for (int a = 2; a < argc; ++a) {
    Params base;
    int sweep_key = -1, sweep_n = 1;
    float sweep_from = 0, sweep_to = 0;
    std::string spec = argv[a];
    size_t pos = 0;
    while (pos < spec.size()) {
      size_t end = spec.find(',', pos);
      if (end == std::string::npos) end = spec.size();
      const std::string kv = spec.substr(pos, end - pos);
      const size_t eq = kv.find('=');
      const int k = key_index(kv.substr(0, eq));
      const std::string val = kv.substr(eq + 1);
      if (val.find(':') != std::string::npos) {
        sweep_key = k;
        std::sscanf(val.c_str(), "%f:%f:%d", &sweep_from, &sweep_to, &sweep_n);
      } else {
        base.v[k] = std::strtof(val.c_str(), nullptr);
      }
      pos = end + 1;
    }
    for (int i = 0; i < sweep_n; ++i) {
      Params p = base;
      std::string label = spec;
      if (sweep_key >= 0) {
        const float t = sweep_n > 1 ? static_cast<float>(i) / (sweep_n - 1) : 0.0f;
        p.v[sweep_key] = sweep_from + (sweep_to - sweep_from) * t;
        char tag[32];
        std::snprintf(tag, sizeof(tag), "%s=%.1f", kKeys[sweep_key], p.v[sweep_key]);
        label = tag;
      }
      render(p, buf);
      std::fwrite(buf, 1, 1024, out);
      std::fprintf(labels, "%d %s\n", frame++, label.c_str());
    }
  }
  std::fclose(out);
  std::fclose(labels);
  std::printf("%d frames, largest eye outline %d points (limit %d)\n", frame, g_max_points, Path::kMaxPoints);
  return 0;
}
