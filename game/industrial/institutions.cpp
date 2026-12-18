#include "game/industrial/civic_models.hpp"
#include "game/industrial/fabrication.hpp"
#include "game/runtime/home_hud_font.hpp"

namespace omg::industrial {
namespace {
using namespace shop;
constexpr Finish porcelain{{.857, .862, .81}, Surface::Weathered},
    limestone{{.677, .631, .537}, Surface::Concrete},
    slate{{.102, .113, .124}, Surface::Concrete},
    vermilion{{.757, .018, .014}, Surface::Enamel},
    fireRed{{.586, .012, .008}, Surface::Coat},
    azure{{.027, .126, .272}, Surface::Coat},
    obsidian{{.008, .023, .031}, Surface::Tint},
    window{{.014, .106, .138}, Surface::RailGlass},
    warm{{.66, .432, .207}, Surface::White};
constexpr double sides[]{-1., 1.};

// Diffuse light through fluted privacy glass. Keep all illuminated panes
// in one layer and modulate their output with the same linear light mask.
Model facade(Tooling &b) {
  for (auto &v : b.layers.at(Surface::RailGlass).vertices) {
    v.metalRough.y = 34;
    auto p = v.position;
    v.uv = {p.x + p.y, p.z};
  }
  auto node = b.layers.extract(Surface::Sign);
  auto &mesh = node.mapped();
  mesh.finalize();
  static const auto mask = [] {
    constexpr int n = 256;
    auto tex = std::make_shared<TextureImage>(
        n, n, true, true, std::vector<uint8_t>(n * n * 4, 255));
    for (int y = 0; y < n; y++)
      for (int x = 0; x < n; x++) {
        double u = (x + .5) / n, v = (y + .5) / n;
        double frame = glm::smoothstep(0., .083, std::min(u, 1. - u));
        double falloff = .19 + .65 * std::exp(-4.72 * (v - .86) * (v - .86));
        double blind =
            .918 + .058 * sin(2 * pi * u * 17.) + .024 * sin(2 * pi * u * 31.);
        double c = falloff * blind * (.7 + .3 * frame);
        if (v > .81 && v < .875 && u > .093 && u < .907)
          c = 1.;
        for (int j = 0; j < 3; j++)
          tex->rgba[(y * n + x) * 4 + j] = uint8_t(c * 255.);
      }
    return tex;
  }();
  Material mat;
  mat.albedoWeight = 1;
  mat.albedoMap = mask;
  mat.roughness = .26;
  mat.emissive = {1.42, .79, .326};
  auto m = b.finish();
  m.push_back({std::make_shared<Mesh>(std::move(mesh)), mat});
  return m;
}
constexpr Finish diffuser{{.171, .121, .077}, Surface::Sign};

// Bilingual wayfinding on the same type stack used by the city HUD.
Piece fascia(V p, double w, double h, std::u32string_view local,
             std::u32string_view english, unsigned background, unsigned paint,
             float glow) {
  constexpr int width = 1536, height = 288;
  auto pixels = std::make_shared<TextureImage>(
      width, height, true, true, std::vector<uint8_t>(width * height * 4, 255));
  auto put = [&](int x, int y, double a) {
    auto index = ((height - 1 - y) * width + x) * 4;
    for (int k = 0; k < 3; k++) {
      auto shift = 16 - 8 * k;
      pixels->rgba[index + k] =
          uint8_t(std::lerp(double((background >> shift) & 255),
                            double((paint >> shift) & 255), a));
    }
  };
  for (int y = 0; y < height; y++)
    for (int x = 0; x < width; x++)
      put(x, y, 0.);
  city::home::hud::Font font;
  auto line = [&](std::u32string_view text, int y, int size) {
    while (font.width(text, size) > width - 72)
      --size;
    int x = (width - font.width(text, size)) / 2;
    for (auto c : text) {
      auto &g = font.get(c, size);
      for (int j = 0; j < g.height; j++)
        for (int i = 0; i < g.width; i++) {
          int u = x + g.left + i, v = y - g.top + j;
          if (u >= 0 && v >= 0 && u < width && v < height) {
            auto opacity = g.coverage[j * g.width + i];
            if (opacity > 92)
              for (int r = 0; r < 4 && u + r < width; r++)
                put(u + r, v, 1.);
          }
        }
      x += g.advance;
    }
  };
  if (font.chinese() && !local.empty()) {
    line(local, 93, 142);
    line(english, 221, 84);
  } else
    line(english, 144, 211);
  Tooling t;
  t.panel(sheet(Surface::Sign), p, w * X, h * Z);
  auto &mesh = t.layers.at(Surface::Sign);
  mesh.finalize();
  Material mat;
  mat.albedoWeight = 1;
  mat.albedoMap = pixels;
  mat.emissive = Color(glow);
  return {std::make_shared<Mesh>(std::move(mesh)), mat};
}

void medicalMark(Tooling &b, V p, double h, Finish f) {
  b.box(f, p, {.326 * h, .088, h}, .019);
  b.box(f, p - .008 * Y, {h, .089, .326 * h}, .019);
}
void rescueVehicle(Tooling &b, V p, bool fire) {
  double w = fire ? 1.32 : 1.07, l = fire ? 4.1 : 2.78, r = fire ? .535 : .401;
  auto paint = fire ? fireRed : enamel;
  auto stripe = fire ? enamel : vermilion;
  auto a = p - l * Y;
  double sill = 2 * r + .098, roof = fire ? 3.24 : 2.523;
  b.box(black, p + r * Z, {w * 1.58, 2 * l - .4, .378}, .071);
  b.box(paint, p + Z * (r + .31), {2 * w - .064, 2 * l - .29, .703}, .11);
  b.box(paint, a + V(0, 1.43, (sill + roof) * .5), {w * 2, 2.46, roof - sill},
        .168);
  b.box(paint, a + V(0, l + 1.248, (roof + sill) * .5),
        {w * 1.99, 2 * l - 2.859, roof - sill}, .096);
  V wind = a + V(0, .129, roof - .911);
  b.box(obsidian, wind, {w * 1.91, .184, 1.181}, .086);
  b.box(window, wind - .081 * Y, {w * 1.799, .084, 1.043}, .038);
  b.box(edge, wind - .13 * Y, {.067, .061, 1.11});
  b.box(paint, a + V(0, .299, sill + .046), {2 * w - .098, .582, .651}, .113);
  b.box(black, a + V(0, .049, r + .247), {w * 1.123, .086, .579}, .035);
  for (int j = 0; j < 6; j++)
    b.box(inox, a + V(0, .001, r + .029 + j * .087), {w * 1.072, .044, .037});
  b.box(silver, a + V(0, .128, r - .159), {w * 1.98, .276, .25}, .055);
  b.box(blue, a + V(0, -.023, r - .143), {.454, .03, .147});
  b.box(black, a + V(0, .929, roof + .078), {1.62, .36, .161}, .027);
  for (double s : sides) {
    b.box(red, a + V(.526 * s, .929, roof + .226), {.57, .323, .171}, .055);
    b.box(lamp, a + V(.216 * s, .929, roof + .226), {.166, .322, .159}, .031);
    b.tube(edge, wind + V(.403 * s, -.154, -.509),
           wind + V(.829 * s, -.154, -.294), .024);
    b.box(charcoal, a + V(w * .778 * s, .093, r + .276), {.405, .158, .306},
          .059);
    b.box(lamp, a + V(w * .778 * s, .015, r + .306), {.332, .064, .122}, .026);
    b.box(amber, a + V(w * .778 * s, .015, r + .18), {.33, .056, .072}, .018);
    V side = a + w * s * X;
    b.box(obsidian, side + V(0, 1.334, roof - .914), {.079, 1.792, 1.088},
          .038);
    b.box(paint, side + V(0, 1.74, roof - .914), {.096, .101, 1.091});
    b.box(stripe, side + V(0, l, sill + .126), {.062, 2 * l - .562, .19});
    b.box(edge, side + V(0, 2.172, sill + .43), {.087, .238, .066}, .021);
    b.tube(edge, side + V(0, .569, roof - .51),
           side + V(.25 * s, .378, roof - .52), .042);
    b.box(black, side + V(.247 * s, .392, roof - .742), {.216, .149, .438},
          .067);
    for (double y : {1.426, 2 * l - 1.271}) {
      V hub = side + V(0, y, r);
      b.tube({{.142, .142, .142}, Surface::Tyre}, hub - s * .31 * X,
             hub + s * .041 * X, r, 36);
      auto lip = [&](int j) {
        return hub + .072 * s * X +
               (r + .04) * (cos(pi * j / 20.) * Y + sin(pi * j / 20.) * Z);
      };
      for (int j = 0; j < 20; j++)
        b.beam(black, lip(j), lip(j + 1), .11, .069);
      b.tube(silver, hub, hub + .063 * s * X, .636 * r, 32);
      rim(b, edge, hub + .072 * s * X, X, .463 * r, .051, 32);
      b.tube(steel, hub, hub + .118 * s * X, .237 * r, 20);
      for (int k = 0; k < 8; k++) {
        auto q = hub + .306 * r * radial(X, k * pi / 4.);
        b.tube(black, q, q + .089 * s * X, .029, 6);
      }
    }
    V rear = p + V(.496 * w * s, l - .161, (sill + roof) * .5);
    b.box(paint, rear, {w * .96, .094, roof - sill - .121}, .031);
    b.box(obsidian, rear + V(0, .05, .238), {w * .701, .048, .566}, .023);
    b.box(edge, rear + V(-w * .317 * s, .081, -.243), {.211, .079, .067}, .022);
    for (double z : {-.491, .516})
      b.box(inox, rear + V(w * .423 * s, .068, z), {.129, .042, .113}, .017);
    b.box(red, p + V(.82 * w * s, l - .123, r + .341), {.236, .089, .297},
          .036);
    b.box(amber, p + V(.82 * w * s, l - .123, r + .119), {.236, .089, .136},
          .036);
    b.box(edge, side + V(0, 2.427, (sill + roof) * .5),
          {.034, .023, roof - sill - .097});
    b.box(steel, side + V(0, 2.341, r - .053), {.177, .591, .096}, .027);
    if (fire) {
      b.box(lamp, side + V(.039 * s, 1.335, sill + .153), {.056, 1.793, .055});
      for (int j = 0; j < 6; j++)
        b.box(safety, side + V(.073 * s, 3.091 + .899 * j, sill - .108),
              {.034, .59, .089});
      b.box(red, side + V(.021 * s, 7.709, roof - .167), {.083, .412, .191},
            .028);
      b.box(steel, side + V(.029 * s, 5.117, roof - .197), {.096, 4.362, .127});
      for (int k = 0; k < 5; k++)
        b.box(lamp, side + V(.071 * s, 3.174 + .938 * k, roof - .197),
              {.039, .368, .079});
      for (int k = 0; k < 3; k++) {
        auto q = side + V(0, 3.553 + k * 1.781, sill + .947);
        b.box(edge, q, {.109, 1.651, 1.733}, .032);
        for (int j = 0; j < 21; j++)
          b.box(silver, q + V(.06 * s, 0, -.768 + j * .077),
                {.043, 1.536, .071});
        b.box(black, q + V(.106 * s, 0, -.641), {.071, .49, .066});
      }
      for (double y : {1.773, 4.268, 7.781})
        b.box(edge, a + V(.399 * s, y, roof + .061), {.209, .184, .141}, .024);
      b.tube(inox, a + V(.399 * s, 1.59, roof + .159),
             a + V(.399 * s, 7.91, roof + .159), .069);
    } else {
      b.box(azure, side + V(0, 3.78, 1.939), {.073, 1.037, .303}, .024);
      b.box(azure, side + V(.02 * s, 3.78, 1.939), {.074, .303, 1.037}, .024);
    }
  }
  if (fire) {
    for (int i = 0; i < 20; i++)
      b.tube(steel, a + V(-.409, 1.7 + i * .322, roof + .16),
             a + V(.409, 1.7 + i * .322, roof + .16), .026, 8);
  } else
    medicalMark(b, a + V(0, -.019, sill + .124), .344, vermilion);
}
void roofPlant(Tooling &b, double w, double d, double h) {
  b.box(edge, {0, d * .5, h + .07}, {w, d, .14});
  for (double s : sides) {
    b.box(silver, {s * (w / 2 - .135), d * .5, h + .362}, {.27, d, .519});
    b.box(silver, {0, d * .5 + s * (d * .5 - .136), h + .363},
          {w - .53, .27, .521});
  }
  for (int i = -1; i <= 1; i++) {
    V q{i * 6.14, d * .57, h + .13};
    b.box(steel, q + 1.038 * Z, {5.439, 3.774, 2.09}, .093);
    for (int j = 0; j < 13; j++)
      b.box(edge, q + V(0, -1.923, .36 + j * .115), {4.91, .13, .069});
    for (double s : sides) {
      auto p = q + V(s * 1.34, 0, 2.1);
      b.tube(black, p, p + .278 * Z, 1.101, 32);
      rim(b, inox, p + .28 * Z, Z, 1.125, .071);
      for (int k = 0; k < 10; k++)
        b.beam(steel, p + .292 * Z, p + .292 * Z + radial(Z, k * pi / 5) * 1.1,
               .127, .049);
    }
  }
}
void lobby(Tooling &b, double half, double floor, double h) {
  b.box({{.451, .463, .46}, Surface::Epoxy}, {0, 5, floor - .102},
        {half * 2, 10, .204});
  b.box(limestone, {0, 9.68, h * .5 + floor}, {half * 2, .478, h});
  b.box(ivory, {0, 4.88, h + floor}, {2 * half, 9.83, .237});
  for (int j = -5; j <= 5; j++) {
    double x = j * half / 6.;
    for (double y : {1.9, 5.5, 8.1})
      b.box(j % 2 ? lamp : warm, {x, y, h + floor - .144}, {1.307, .523, .076});
    b.panel(diffuser, {x, 9.421, floor + h * .55}, X * (half / 6. - .159),
            Z * (h - .914));
    b.box(steel, {x, 9.387, floor + h * .63}, {half / 6., .117, .084});
    b.box(steel, {x, .065, h * .5 + floor}, {.086, .133, h});
    if (j != 0)
      b.panel(glass, {x + (j < 0 ? -.5 : .5) * half / 6., .116, h * .5 + floor},
              X * (half / 6.), h * Z);
  }
  for (double z : {.943, 2.659, h - .108})
    b.box(inox, {0, .026, z + floor}, {half * 2, .137, .097});
  for (double s : sides) {
    V q{s * 1.51, .062, floor + 1.279};
    b.panel(glass, {s * half / 12., .139, floor + h * .5}, X * (half / 6.),
            h * Z);
    b.box(steel, {s * .749, .097, floor + 2.668}, {1.531, .223, .175}, .031);
    for (double v : {-.378, .378}) {
      auto handle = q + v * Z;
      b.tube(inox, handle, handle - .138 * Y, .031, 12);
    }
    b.box(inox, q, {.084, .152, 2.553});
    b.tube(inox, q - .136 * Y - .378 * Z, q - .136 * Y + .378 * Z, .036);
    b.box(wood, {s * (half - .38), 4.84, floor + h * .5}, {.71, 9.68, h});
    auto exit = V(s * 1.379, 9.394, floor + 1.406);
    b.box(edge, exit, {2.741, .217, 2.811});
    b.box(window, exit - .123 * Y, {2.581, .067, 2.659});
    b.box(inox, exit - .174 * Y, {.091, .077, 2.668});
    b.box(teal, exit + V(0, -.068, 1.714), {1.413, .176, .41});
    b.box(lamp, exit + V(0, -.163, 1.714), {.796, .077, .101});
  }
}
void ribbons(Tooling &b, double w, double d, double base, int floors,
             Finish wall) {
  for (int k = 0; k < floors; k++) {
    double z = base + 3.84 * k;
    b.box(wall, {0, d * .5, z + 1.92}, {w - .568, d - .396, 3.84});
    for (double s : sides) {
      b.box(wall, {0, d * .5 + s * (d * .5 - .13), z + .655}, {w, .337, 1.31});
      b.box(wall, {s * (w * .5 - .126), d * .5, z + .655}, {.31, d, 1.31});
      b.box(silver, {0, d * .5 + s * (d * .5 - .082), z + 1.31},
            {w, .455, .081});
      for (int i = 0; i < int(w / 2); i++) {
        V q{1. - w / 2 + 2. * i, d * .5 + s * (d * .5 - .123), z + 2.574};
        b.box(edge, q, {1.987, .136, 2.508});
        b.box(window, q + s * .078 * Y, {1.862, .068, 2.372});
        b.box(silver, q + s * .121 * Y + .609 * Z, {1.892, .053, .052});
        if ((i * 7 + (i / 3) + k * 5 + k * k) % 13 < 4) {
          double drop = .291 * ((3 * i + 2 * k) % 5);
          b.panel(diffuser, q + .119 * s * Y + (.349 + .5 * drop) * Z,
                  -s * 1.822 * X, (1.593 - drop) * Z);
          if ((i + k) % 3 == 1)
            b.box(warm, q + .135 * s * Y + .905 * Z, {1.428, .059, .069});
        }
        if ((i / 2 + k) % 3 == 1) {
          for (int slot = 0; slot < 4; slot++)
            b.box(steel, q + .31 * s * Y + (.715 + .142 * slot) * Z,
                  {1.976, .514, .049});
        }
        b.box(steel, q + .143 * s * Y - .442 * Z, {1.94, .104, .059});
        b.box(edge, q + .154 * s * Y + .747 * X, {.047, .095, 2.317});
      }
      for (int i = 0; i < int(d / 2); i++) {
        V q{s * (w * .5 - .162), 1. + i * 2., z + 2.574};
        b.box(edge, q, {.14, 1.99, 2.529});
        b.box(window, q + .081 * s * X, {.073, 1.856, 2.377});
        if ((i * 3 + (i / 2) + k * 7 + k * k) % 11 < 4)
          b.panel(diffuser, q + .13 * s * X + .38 * Z, s * 1.812 * Y,
                  1.544 * Z);
        b.box(steel, q + .141 * s * X - .408 * Z, {.11, 1.882, .069});
        if (i % 2 == 0)
          b.box(wall, q + V(.165 * s, .932, 0), {.336, .178, 2.57});
      }
    }
  }
}

Model medicalCentre() {
  Tooling b;
  ribbons(b, 48, 42, 5.78, 6, porcelain);
  roofPlant(b, 48, 42, 28.82);
  lobby(b, 10., 0., 5.78);
  b.box(limestone, {0, 25.854, 2.89}, {47.97, 32.292, 5.78});
  for (double s : sides) {
    b.box(slate, {17. * s, 5., 2.89}, {14., 10., 5.78});
    for (int i = 0; i < 7; i++) {
      auto a = V((11. + 2 * i) * s, -.117, 2.849);
      b.box(window, a, {1.811, .273, 4.714});
      b.box(steel, a + V(.641, -.171, 0), {.084, .079, 4.713});
      b.box(porcelain, a + V(.968 * s, -.125, 0), {.202, .518, 5.71});
      b.box(steel, a + V(0, -.167, .871), {1.897, .144, .147});
    }
    for (int i = 0; i < 5; i++) {
      V chair{s * 7.983, 1.213 + i * .601, .432};
      b.box(teal, chair, {.56, .571, .092}, .042);
      b.box(teal, chair + s * .272 * X + .268 * Z, {.091, .567, .571}, .042);
      b.box(steel, chair - .221 * Z, {.099, .076, .435});
      b.box(steel, chair - .412 * Z, {.472, .096, .04});
    }
    b.box(wood, {s * 5.26, 4.971, .641}, {5.99, 1.06, 1.282}, .061);
    b.box(limestone, {s * 5.26, 4.971, 1.333}, {6.34, 1.308, .139}, .039);
    for (double d : sides) {
      b.box(navy, {s * 5.26 + d * 1.74, 4.972, 1.67}, {.817, .141, .512}, .028);
      auto q = V(s * (8.76 + d * .366), -2.57, 0);
      b.box(inox, q + 2.297 * Z, {.464, .584, 4.594}, .041);
      b.box(black, q + .508 * Z, {.479, .622, 1.016});
      for (int j = 0; j < 4; j++) {
        auto v = q + V(0, -.324, .122 + j * .227);
        b.beam(safety, v - V(.207, 0, .105), v + V(.207, 0, .105), .028, .104);
      }
    }
    for (int i = 0; i < 11; i++)
      b.box(porcelain, {s * (7.64 + i * 1.49), -.223, 17.236},
            {.215, .738, 22.864});
  }
  b.box(limestone, {0, -.381, 17.27}, {14.395, .641, 23.06});
  // Continuous rainscreen over the core. Projecting transoms read as
  // storey joints at street scale without undersampled gaps in the wall.
  b.box(porcelain, {0, -.717, 17.29}, {14.29, .18, 22.94}, .064);
  for (double z : {6.94, 12.64, 19.35, 25.43, 28.62})
    b.box(limestone, {0, -.839, z}, {13.32, .084, .112}, .016);
  for (double side : sides) {
    b.box(teal, {side * 6.866, -.869, 17.36}, {.531, .216, 22.37});
    for (int k = 0; k < 6; k++) {
      double h = 6.7 + k * 3.843;
      b.box(edge, {side * 15.523, -.365, h}, {16.73, .773, .156});
      b.box(silver, {side * 15.523, -.779, h}, {16.732, .101, .19});
    }
    b.box(navy, {side * 6.17, -.872, 11.07}, {.44, .204, 8.09});
  }
  for (int k = 0; k < 7; k++) {
    b.box(steel, {0, -.877, 8.193 + k * .479}, {10.98, .438, .117});
  }
  b.box(vermilion, {0, -.84, 22.557}, {4.36, .206, 4.36}, .081);
  medicalMark(b, {0, -1.003, 22.557}, 3.279, enamel);
  b.box(red, {0, -4.481, 4.556}, {20.587, .072, .117});
  b.box(lamp, {0, -4.314, 4.387}, {20.118, .166, .063});
  b.box(lamp, {0, -.832, 4.393}, {19.79, .12, .079});
  for (double side : sides) {
    b.box(red, {side * 10.315, -2.139, 4.556}, {.072, 4.732, .117});
    for (int i = 0; i < 7; i++) {
      auto q = V((11. + 2 * i) * side, -.271, 3.959);
      b.panel(diffuser, q, 1.738 * X, 1.527 * Z);
      b.box(inox, q + .671 * X, {.047, .071, 1.567});
    }
    for (int i = 0; i < 4; i++) {
      V q{side * (3.212 + 1.712 * i), .045, 3.566};
      b.panel(diffuser, q, 1.539 * X, 1.338 * Z);
      b.box(steel, q - .044 * Y - .684 * Z, {1.671, .117, .094});
    }
  }
  b.box(vermilion, {0, -2.114, 5.062}, {20.661, 4.751, 1.113}, .073);
  b.box(inox, {0, -2.114, 5.616}, {20.737, 4.801, .113}, .028);
  b.box(ivory, {0, -2.114, 4.461}, {20.446, 4.55, .112});
  for (int i = -5; i <= 5; i++) {
    for (double y : {-1.047, -3.61})
      b.tube(lamp, {i * 1.749, y, 4.422}, {i * 1.749, y, 4.382}, .169, 20);
  }
  for (double s : sides) {
    medicalMark(b, {s * 8.886, -4.519, 5.077}, .816, lamp);
    for (int i = 0; i < 3; i++) {
      auto v = V(s * (7.089 + i * .302), -4.51, 5.044);
      b.beam(ivory, v - V(.146, 0, .356), v + V(.146, 0, .356), .065, .126);
    }
  }
  auto m = facade(b);
  m.push_back(fascia({0, -.828, 16.82}, 12.566, 2.655, U"市人民医院",
                     U"GENERAL HOSPITAL", 0x003543, 0xf4fffb, 1.34f));
  m.push_back(fascia({0, -4.502, 5.043}, 7.648, 1.013, U"急诊", U"EMERGENCY",
                     0xa90313, 0xfffcf1, 2.36f));
  return m;
}
void robot(Tooling &b, V foot, double sign) {
  auto orangePaint = Finish{{.951, .171, .012}, Surface::Enamel};
  b.box(azure, foot + .431 * Z, {1.214, 1.214, .862}, .074);
  b.tube(edge, foot + .861 * Z, foot + 1.122 * Z, .552, 32);
  V shoulder = foot + 1.414 * Z, elbow = shoulder + V(-.74 * sign, 0, 1.756),
    wrist = elbow + V(1.881 * sign, 0, -.469);
  for (auto a : {shoulder, elbow, wrist}) {
    b.tube(orangePaint, a - .346 * Y, a + .346 * Y, .373, 32);
    b.tube(edge, a - .421 * Y, a - .343 * Y, .242, 24);
    rim(b, inox, a - .421 * Y, Y, .215, .026, 24);
  }
  b.beam(orangePaint, shoulder, elbow, .476, .597);
  b.beam(orangePaint, elbow, wrist, .446, .492);
  b.tube(inox, wrist, wrist - .756 * Z, .141, 24);
  for (double s : sides)
    b.box(iron, wrist + V(.163 * s, 0, -.836), {.078, .236, .303});
  hose(b, black, shoulder + .213 * Y, elbow + V(-.77 * sign, 0, 2.501), wrist,
       .081);
}
Model institute() {
  Tooling b;
  ribbons(b, 36, 30, 7.537, 4, limestone);
  roofPlant(b, 36, 30, 22.897);
  b.box(limestone, {0, 19.817, 3.77}, {35.93, 20.361, 7.54});
  lobby(b, 17.91, 1.092, 6.445);
  b.box(slate, {0, 4.971, .462}, {35.818, 9.929, .921});
  for (int j = 0; j < 7; j++) {
    auto p = V(0, -2.6 + .4 * j, .078 + .156 * j);
    b.box(limestone, p, {30.41, .411, .156}, .017);
    b.box(inox, p + V(0, -.194, .063), {30.361, .036, .027});
  }
  for (double s : sides) {
    for (double x : {5.5, 13.75})
      rail(b, {x * s, -2.654, .146}, {x * s, -.101, 1.089}, 1.057, inox);
    b.box(slate, {s * 16.61, -1.21, .696}, {2.624, 2.783, 1.392}, .041);
    b.box(limestone, {s * 16.61, -1.21, 1.427}, {2.793, 2.89, .131}, .026);
    b.box(edge, {s * 16.481, -.796, 4.281}, {.712, 2.16, 6.181});
    for (int i = 0; i < 2; i++) {
      double x = s * (6.377 + i * 6.163);
      robot(b, {x, 3.193, 1.092}, i == 0 ? s : -s);
      b.box(steel, {x, 3.622, 1.222}, {5.72, 3.767, .26});
      rail(b, {x - 2.58, 1.951, 1.389}, {x + 2.58, 1.951, 1.389}, 1.13, safety);
    }
    for (int i = 0; i < 16; i++) {
      auto x = s * (6.25 + i * .723);
      b.box(wood, {x, -.421, 15.28}, {.289, .981, 15.418}, .027);
      for (int j = 0; j < 4; j++)
        b.box(edge, {x, -.414, 7.85 + j * 3.84}, {.318, 1.011, .099});
    }
  }
  b.box(lamp, {0, -2.659, 6.911}, {33.473, .133, .093});
  b.box(steel, {0, -1.214, 7.321}, {34.351, 3.052, .774}, .043);
  b.box(wood, {0, -2.796, 7.386}, {34.402, .167, .581}, .021);
  for (int i = -7; i <= 7; i++) {
    V a{i * 2.166, -1.667, 6.893};
    b.box(lamp, a, {.984, .43, .084});
    b.beam(edge, a + .396 * Y, a + V(.87, 1.62, -1.42), .143, .151);
  }
  b.box(porcelain, {0, -.382, 15.411}, {11.47, .939, 15.42}, .061);
  for (double x : {-5.51, 5.51})
    b.box(inox, {x, -.901, 15.411}, {.165, .135, 15.41}, .023);
  for (int k = 0; k < 9; k++)
    b.box(wood, {0, -.916, 8.217 + .31 * k}, {10.161, .264, .156}, .032);
  auto m = facade(b);
  m.push_back(fascia({0, -.871, 17.241}, 10.611, 2.444, U"职业技术学院",
                     U"VOCATIONAL COLLEGE", 0x132733, 0xfff8dd, 1.12f));
  m.push_back(fascia({0, -.87, 13.142}, 10.134, 1.712, U"智能制造实训中心",
                     U"ROBOTICS TRAINING HALL", 0x132733, 0xfff8dd, 1.12f));
  return m;
}
void bay(Tooling &b, double x) {
  b.panel(diffuser, {x, 11.154, 3.679}, 7.321 * X, 3.211 * Z);
  for (int i = -2; i <= 2; i++)
    b.box(edge, {x + i * 1.41, 11.068, 3.711}, {.084, .194, 3.312});
  for (double s : sides) {
    b.box(lamp, {x + s * 3.259, .215, 5.006}, {.172, .312, .088});
    b.box(lamp, {x + s * 3.61, 5.361, 4.246}, {.132, 9.614, .111});
    b.box(safety, {x + s * 1.677, 4.011, .042}, {.111, 8.014, .016});
    b.box(steel, {x + s * 3.817, -.157, 2.473}, {.389, .349, 4.943});
  }
  b.box(slate, {x, 11.5, 2.901}, {7.99, .611, 5.802});
  b.box({{.362, .383, .399}, Surface::Epoxy}, {x, 5.849, .019},
        {7.986, 11.613, .038});
  b.box(ivory, {x, 5.789, 5.718}, {7.997, 11.61, .151});
  for (double s : sides) {
    b.box(slate, {x + 3.816 * s, 5.756, 2.899}, {.354, 11.631, 5.798});
    for (int i = 0; i < 4; i++)
      b.box(lamp, {x + 2.097 * s, 1.41 + 2.56 * i, 5.611}, {2.416, .361, .076});
    for (int k = 0; k < 4; k++) {
      V p{x + s * (3.423 - k * .328), .387 + (k % 2) * .017, 2.679};
      auto across = normalize(V(1., s * (k % 2 ? 1.978 : -1.978), 0));
      auto n = cross(Z, across);
      glm::dmat3 frame{across, n, Z};
      b.box(vermilion, p, {.728, .151, 5.28}, .037, frame);
      for (int j = -1; j <= 1; j++) {
        V a = p + 1.018 * j * Z - .079 * n;
        b.box(obsidian, a, {.583, .05, .918}, .018, frame);
        b.box(window, a - .029 * n, {.511, .033, .83}, .011, frame);
      }
    }
    b.tube(inox, {x + s * 2.071, -.161, .019}, {x + s * 2.071, -.161, 1.072},
           .106, 16);
    b.tube(safety, {x + s * 2.071, -.161, .762}, {x + s * 2.071, -.161, .966},
           .11, 16);
    b.box(warm, {x + s * 3.786, -.358, 3.662}, {.184, .164, 1.003}, .04);
  }
  b.box(fireRed, {x, -.18, 5.391}, {7.233, .686, .632});
  b.box(red, {x, -.54, 5.619}, {7.33, .082, .09});
  if (x != 2.)
    rescueVehicle(b, {x, 5.026, .038}, true);
}
Model brigade() {
  Tooling b;
  for (double x : {-14., -6., 2., 10.})
    bay(b, x);
  b.box(slate, {-2., 17.76, 2.873}, {32., 12.48, 5.746});
  b.box(slate, {-2., 12., 10.119}, {32., 24., 8.781});
  // Recessed running bond. Group by course and vary firing tone subtly.
  for (int row = 0; row < 47; row++) {
    double z = 5.832 + row * .184;
    for (int i = 0; i < 48; i++) {
      double lo = -18. + i * (2. / 3.) + (row % 2) * .333;
      double w = i == 47 && row % 2 ? .32 : .652;
      float v = .079f + .007f * ((i * 191 + row * 31 + i * row) % 8);
      b.box({{v, .953f * v, .941f * v}, Surface::Concrete},
            {lo + .5 * w, -.029, z}, {w, .062 + .009 * ((i + row) % 3), .169});
    }
  }
  for (double x : {-17.81, -10.14, 5.92, 13.733}) {
    b.box(edge, {x, -.177, 10.241}, {.172, .369, 8.491});
    for (double z : {6.231, 10.369, 14.187})
      b.box(steel, {x, -.207, z}, {.223, .406, .191});
    auto lampBase = V(x, -.473, 6.919);
    b.box(black, lampBase, {.329, .387, .508}, .055);
    for (double s : sides) {
      V tip = lampBase + s * .27 * Z;
      b.tube(steel, tip, tip + s * .11 * Z, .212, 16);
      b.tube(lamp, tip + s * .109 * Z, tip + s * .171 * Z, .192, 16);
    }
  }
  b.box(edge, {-2., -.162, 9.097}, {16.427, .307, 2.831}, .066);
  b.box(fireRed, {-2., -.236, 7.811}, {16.301, .286, .192});
  b.box(red, {-2., -.379, 7.863}, {16.25, .061, .059});
  b.box(steel, {-2., -.351, 10.571}, {16.511, .427, .105});
  for (double x : {-9.81, 5.816})
    for (double z : {8.163, 10.029})
      b.tube(inox, {x, -.287, z}, {x, -.369, z}, .084, 6);
  for (int i = 0; i < 4; i++) {
    auto p = V(-17.917, 3.51 + i * 5.44, 9.863);
    b.box(edge, p, {.35, 4.21, 5.161});
    for (int j = 0; j < 4; j++) {
      auto q = p + V(-.191, 1.005 * (j - 1.5), 0);
      b.box(window, q, {.071, .931, 4.901});
      for (double z : {-1.139, 1.139})
        b.panel(diffuser, q - .054 * X + z * Z, -.91 * Y, 1.657 * Z);
    }
  }
  b.box(edge, {-2., 11.86, 14.62}, {32.537, 24.27, .241});
  b.box(red, {-2., -.282, 14.553}, {32.379, .076, .119});
  for (double x : {-15.92, -12.641, 8.575, 11.868})
    for (double z : {8.58, 12.14}) {
      V q{x, -.138, z};
      b.box(edge, q, {2.842, .321, 2.443}, .032);
      for (int i = -1; i <= 1; i++) {
        b.box(window, q + V(.876 * i, -.175, 0), {.806, .064, 2.241});
        auto pane = q + V(.876 * i, -.214, .152);
        b.panel(diffuser, pane, .788 * X, 1.912 * Z);
        for (double bar : {-.541, .32})
          b.box(edge, pane - .027 * Y + bar * Z, {.848, .074, .066});
        b.box(warm, q + V(.876 * i, -.228, .652), {.684, .032, .113});
      }
      b.box(edge, q + V(0, -.267, 1.204), {3.112, .741, .126});
      for (double s : sides)
        b.box(steel, q + V(s * 1.397, -.195, 0), {.109, .416, 2.399});
      b.box(steel, q + V(0, -.169, -1.228), {3.006, .516, .116});
    }
  V badge{-1.947, -.43, 12.233};
  b.tube(safety, badge + .206 * Y, badge, 1.157, 12);
  b.tube(fireRed, badge, badge - .117 * Y, .981, 20);
  rim(b, safety, badge - .118 * Y, Y, .931, .067);
  for (double s : sides)
    b.beam(safety, badge + V(.473 * s, -.158, -.51),
           badge + V(-.473 * s, -.158, .51), .129, .146);
  b.box(slate, {15.96, 12., 10.244}, {4.073, 24., 20.488});
  for (int i = 0; i < 5; i++) {
    auto q = V(15.978, 0, 2.977 + i * 3.764);
    b.box(window, q, {2.513, .397, 2.464});
    b.panel(diffuser, q - .217 * Y, 2.389 * X, 2.276 * Z);
    b.box(inox, q - .257 * Y, {.118, .116, 2.421});
    for (double s : sides) {
      rail(b, q + V(s * 2.291, -1.721, -1.084), q + V(s * 2.291, .018, -1.084),
           1.036, steel);
      b.box(steel, q + V(s * 1.307, -.183, 0), {.173, .378, 2.514});
    }
    b.box(steel, q + V(0, -.758, -1.194), {4.74, 2.011, .238});
    rail(b, q + V(-2.291, -1.721, -1.084), q + V(2.291, -1.721, -1.084), 1.036,
         steel);
    b.box(red, q + V(0, -1.773, -1.213), {4.69, .044, .085});
    b.box(warm, q + V(0, -.43, 1.334), {1.987, 1.019, .11});
  }
  for (double s : sides)
    for (double d : sides)
      b.box(edge, {15.96 + s * 1.829, 2.52 + d * 2.264, 21.978},
            {.286, .286, 3.15});
  b.box(fireRed, {15.96, 2.52, 23.557}, {4.766, 5.654, .462});
  b.box(red, {15.96, -.325, 23.634}, {4.718, .069, .161});
  auto m = facade(b);
  m.push_back(fascia({-2., -.329, 9.11}, 15.95, 2.445, U"消防救援站",
                     U"FIRE AND RESCUE", 0x101723, 0xffefdc, 1.61f));
  m.push_back(fascia({15.96, -.224, 19.414}, 3.612, 1.17, U"", U"119", 0x25282c,
                     0xff2726, 1.09f));
  return m;
}
} // namespace
void CivicModels::institutions() {
  hospital = medicalCentre();
  school = institute();
  fire = brigade();
  Tooling fleet;
  rescueVehicle(fleet, {}, true);
  appliance = fleet.finish();
  rescueVehicle(fleet, {}, false);
  van = fleet.finish();
}
} // namespace omg::industrial
