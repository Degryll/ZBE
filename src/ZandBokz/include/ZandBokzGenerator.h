#ifndef ZANDBOKZ_ZANDBOKZ_GENERATOR_H_
#define ZANDBOKZ_ZANDBOKZ_GENERATOR_H_

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <random>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>
#include <spdlog/spdlog.h>

namespace zandbokz {

class ZandBokzGenerator {
  public:

  // Parametros ajustables: cambialos y vuelve a iniciar ZandBokz.
  struct CaveGenerationParameters {
    // Cantidad de voxeles de la grilla en cada eje.
    int gridX = 8;
    int gridY = 8;
    int gridZ = 8;
    // Longitud del lado de cada voxel en unidades del mundo.
    double voxelSize = 1000.0;
    // Frecuencia espacial inicial del ruido; valores mayores producen variaciones mas pequenas.
    double noiseFrequency = 0.085;
    // Numero de capas de ruido combinadas para calcular la densidad.
    int noiseOctaves = 4;
    // Factor por el que se reduce la amplitud del ruido en cada capa.
    double noiseAmplitudeDecay = 0.5;
    // Factor por el que aumenta la frecuencia del ruido en cada capa.
    double noiseFrequencyMultiplier = 2.0;
    // Densidad minima para considerar solido un voxel.
    double solidThreshold = 0.52;
    // Radio del tunel principal, medido en unidades de voxel.
    double mainTunnelRadius = 3.2;
    // Radio del tunel ramificado, medido en unidades de voxel.
    double branchTunnelRadius = 1.8;
    // Coordenada Z inicial de la rama en la grilla.
    double branchStartZ = 2.0;
    // Desplazamiento X del extremo de la rama respecto a su inicio, en voxeles.
    double branchEndOffsetX = 6.0;
    // Desplazamiento Y del extremo de la rama respecto a su inicio, en voxeles.
    double branchEndOffsetY = 1.5;
    // Coordenada Z del extremo de la rama en la grilla.
    double branchEndZ = 12.0;
    // Amplitud de la curva sinusoidal del tunel principal en X, en voxeles.
    double mainTunnelXAmplitude = 4.5;
    // Amplitud de la curva cosenoidal del tunel principal en Y, en voxeles.
    double mainTunnelYOffset = 2.5;
    // Frecuencia de oscilacion del tunel principal en X, en radianes por voxel.
    double mainTunnelXFrequency = 0.19;
    // Frecuencia de oscilacion del tunel principal en Y, en radianes por voxel.
    double mainTunnelYFrequency = 0.16;
    // Coordenada Z del goal dentro del tunel principal, en la grilla.
    double goalTunnelZ = 1.5;
    // Modelos elegibles para representar ambos triangulos de cada cuadrado.
    std::vector<std::string> triangleModels{"Triangulo"};
    // exact minimiza cuadrados; greedy prioriza rapidez; auto aplica el limite configurado.
    std::string squarePartitionMode = "exact";
    // Maximo de celdas ocupadas por componente para usar exact en modo auto.
    int exactPartitionMaxCells = 64;
  };

  static CaveGenerationParameters loadConfiguration(const std::filesystem::path& url) {
    std::ifstream inputFile(url);
    if (!inputFile) {
      throw std::runtime_error("No se pudo abrir la configuracion procedural: " + url.string());
    }

    nlohmann::json config;
    inputFile >> config;
    if (!config.is_object()) {
      throw std::runtime_error("La configuracion procedural debe ser un objeto JSON: " + url.string());
    }

    CaveGenerationParameters parameters;
    const auto loadIfPresent = [&config](const char* key, auto& value) {
      const auto entry = config.find(key);
      if (entry != config.end()) {
        entry->get_to(value);
      }
    };
    loadIfPresent("gridX", parameters.gridX);
    loadIfPresent("gridY", parameters.gridY);
    loadIfPresent("gridZ", parameters.gridZ);
    loadIfPresent("voxelSize", parameters.voxelSize);
    loadIfPresent("noiseFrequency", parameters.noiseFrequency);
    loadIfPresent("noiseOctaves", parameters.noiseOctaves);
    loadIfPresent("noiseAmplitudeDecay", parameters.noiseAmplitudeDecay);
    loadIfPresent("noiseFrequencyMultiplier", parameters.noiseFrequencyMultiplier);
    loadIfPresent("solidThreshold", parameters.solidThreshold);
    loadIfPresent("mainTunnelRadius", parameters.mainTunnelRadius);
    loadIfPresent("branchTunnelRadius", parameters.branchTunnelRadius);
    loadIfPresent("branchStartZ", parameters.branchStartZ);
    loadIfPresent("branchEndOffsetX", parameters.branchEndOffsetX);
    loadIfPresent("branchEndOffsetY", parameters.branchEndOffsetY);
    loadIfPresent("branchEndZ", parameters.branchEndZ);
    loadIfPresent("mainTunnelXAmplitude", parameters.mainTunnelXAmplitude);
    loadIfPresent("mainTunnelYOffset", parameters.mainTunnelYOffset);
    loadIfPresent("mainTunnelXFrequency", parameters.mainTunnelXFrequency);
    loadIfPresent("mainTunnelYFrequency", parameters.mainTunnelYFrequency);
    loadIfPresent("goalTunnelZ", parameters.goalTunnelZ);
    loadIfPresent("triangleModels", parameters.triangleModels);
    loadIfPresent("squarePartitionMode", parameters.squarePartitionMode);
    loadIfPresent("exactPartitionMaxCells", parameters.exactPartitionMaxCells);
    validateTriangleModels(parameters);
    validateSquarePartitionSettings(parameters);
    return parameters;
  }

  private:

  struct Point3 {
    double x;
    double y;
    double z;
  };

  struct Quaternion {
    double x;
    double y;
    double z;
    double w;
  };

  struct AxisAngle {
    double x;
    double y;
    double z;
    double angle;
  };

  struct SquareCandidate {
    int row;
    int column;
    int size;
  };

  struct SquareSolution {
    std::size_t count;
    SquareCandidate firstSquare;
  };

  struct FaceMask {
    int rows = 0;
    int columns = 0;
    std::size_t cellCount = 0;
    std::vector<std::uint64_t> words;
  };

  struct FaceComponent {
    int rowOffset;
    int columnOffset;
    FaceMask cells;
  };

  static void validateTriangleModels(const CaveGenerationParameters& parameters) {
    if (parameters.triangleModels.empty()
        || std::any_of(parameters.triangleModels.begin(), parameters.triangleModels.end(),
                       [](const std::string& model) { return model.empty(); })) {
      throw std::invalid_argument("triangleModels debe contener al menos un nombre de modelo.");
    }
  }

  static void validateSquarePartitionSettings(const CaveGenerationParameters& parameters) {
    if (parameters.squarePartitionMode != "exact"
        && parameters.squarePartitionMode != "greedy"
        && parameters.squarePartitionMode != "auto") {
      throw std::invalid_argument(
          "squarePartitionMode debe ser 'exact', 'greedy' o 'auto'."
      );
    }
    if (parameters.exactPartitionMaxCells < 0) {
      throw std::invalid_argument("exactPartitionMaxCells no puede ser negativo.");
    }
  }

  static Quaternion multiply(const Quaternion& a, const Quaternion& b) {
    return {
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z
    };
  }

  static Quaternion quaternionFromAxisAngle(double x, double y, double z, double angle) {
    const double halfAngle = angle * 0.5;
    const double sine = std::sin(halfAngle);
    return {x * sine, y * sine, z * sine, std::cos(halfAngle)};
  }

  static Point3 rotateVector(const Quaternion& rotation, const Point3& vector) {
    const Point3 quaternionVector{rotation.x, rotation.y, rotation.z};
    const Point3 cross{
        quaternionVector.y * vector.z - quaternionVector.z * vector.y,
        quaternionVector.z * vector.x - quaternionVector.x * vector.z,
        quaternionVector.x * vector.y - quaternionVector.y * vector.x
    };
    const Point3 secondCross{
        quaternionVector.y * cross.z - quaternionVector.z * cross.y,
        quaternionVector.z * cross.x - quaternionVector.x * cross.z,
        quaternionVector.x * cross.y - quaternionVector.y * cross.x
    };
    return {
        vector.x + 2.0 * (rotation.w * cross.x + secondCross.x),
        vector.y + 2.0 * (rotation.w * cross.y + secondCross.y),
        vector.z + 2.0 * (rotation.w * cross.z + secondCross.z)
    };
  }

  static AxisAngle axisAngleFromQuaternion(const Quaternion& rotation) {
    const double w = std::clamp(rotation.w, -1.0, 1.0);
    const double angle = 2.0 * std::acos(w);
    const double sine = std::sqrt(std::max(0.0, 1.0 - w * w));
    if (sine < 1e-8) {
      return {0.0, 1.0, 0.0, 0.0};
    }
    return {rotation.x / sine, rotation.y / sine, rotation.z / sine, angle};
  }

  class ValueNoise3D {
  public:
    explicit ValueNoise3D(std::uint32_t seed) {
      for (std::uint32_t i = 0; i < permutation_.size(); ++i) {
        permutation_[i] = i;
      }

      std::uint32_t state = seed;
      for (std::size_t i = permutation_.size(); i > 1; --i) {
        state = state * 1664525u + 1013904223u;
        std::size_t j = state % i;
        std::swap(permutation_[i - 1], permutation_[j]);
      }
    }

    double sample(double x, double y, double z) const {
      const int ix = static_cast<int>(std::floor(x));
      const int iy = static_cast<int>(std::floor(y));
      const int iz = static_cast<int>(std::floor(z));
      const double tx = fade(x - ix);
      const double ty = fade(y - iy);
      const double tz = fade(z - iz);

      const double c000 = hash(ix, iy, iz);
      const double c100 = hash(ix + 1, iy, iz);
      const double c010 = hash(ix, iy + 1, iz);
      const double c110 = hash(ix + 1, iy + 1, iz);
      const double c001 = hash(ix, iy, iz + 1);
      const double c101 = hash(ix + 1, iy, iz + 1);
      const double c011 = hash(ix, iy + 1, iz + 1);
      const double c111 = hash(ix + 1, iy + 1, iz + 1);

      const double c00 = lerp(c000, c100, tx);
      const double c10 = lerp(c010, c110, tx);
      const double c01 = lerp(c001, c101, tx);
      const double c11 = lerp(c011, c111, tx);
      const double c0 = lerp(c00, c10, ty);
      const double c1 = lerp(c01, c11, ty);
      return lerp(c0, c1, tz);
    }

  private:
    static double fade(double t) {
      return t * t * t * (t * (t * 6.0 - 15.0) + 10.0);
    }

    static double lerp(double a, double b, double t) {
      return a + (b - a) * t;
    }

    double hash(int x, int y, int z) const {
      const std::uint32_t a = static_cast<std::uint32_t>(x) & 255u;
      const std::uint32_t b = static_cast<std::uint32_t>(y) & 255u;
      const std::uint32_t c = static_cast<std::uint32_t>(z) & 255u;
      const std::uint32_t h = permutation_[(
          permutation_[(permutation_[a] + b) & 255u] + c
      ) & 255u];
      return static_cast<double>(h) / 255.0;
    }

    std::array<std::uint32_t, 256> permutation_{};
  };

  static double fractalNoise(const ValueNoise3D& noise, double x, double y, double z,
                      const CaveGenerationParameters& parameters) {
    double value = 0.0;
    double amplitude = 1.0;
    double frequency = parameters.noiseFrequency;
    double amplitudeSum = 0.0;

    for (int octave = 0; octave < parameters.noiseOctaves; ++octave) {
      value += noise.sample(x * frequency, y * frequency, z * frequency) * amplitude;
      amplitudeSum += amplitude;
      amplitude *= parameters.noiseAmplitudeDecay;
      frequency *= parameters.noiseFrequencyMultiplier;
    }

    return value / amplitudeSum;
  }

  static double distanceToSegment(const Point3& point, const Point3& a, const Point3& b) {
    const Point3 ab{b.x - a.x, b.y - a.y, b.z - a.z};
    const Point3 ap{point.x - a.x, point.y - a.y, point.z - a.z};
    const double abLengthSquared = ab.x * ab.x + ab.y * ab.y + ab.z * ab.z;
    const double t = abLengthSquared > 0.0
        ? std::clamp((ap.x * ab.x + ap.y * ab.y + ap.z * ab.z) / abLengthSquared, 0.0, 1.0)
        : 0.0;
    const Point3 closest{
        a.x + ab.x * t,
        a.y + ab.y * t,
        a.z + ab.z * t
    };
    const double dx = point.x - closest.x;
    const double dy = point.y - closest.y;
    const double dz = point.z - closest.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
  }

  static nlohmann::ordered_json makeTriangle(double x, double y, double z,
                                      const AxisAngle& rotation, double scale,
                                      const std::string& model) {
    nlohmann::ordered_json triangle;
    triangle["uint"]["gidIdx"] = nlohmann::json::array({model});
    triangle["double"]["radsIdx"] = nlohmann::json::array({rotation.angle});
    triangle["double"]["scaleIdx"] = nlohmann::json::array({scale});
    triangle["V3D"]["positionIdx"] = nlohmann::json::array({x, y, z});
    triangle["V3D"]["orientationIdx"] =
        nlohmann::json::array({rotation.x, rotation.y, rotation.z});
    triangle["V3D"]["positionAIdx"] = nlohmann::json::array({0.0, 0.0, 0.0});
    triangle["V3D"]["positionBIdx"] = nlohmann::json::array({0.0, 0.0, 0.0});
    triangle["V3D"]["positionCIdx"] = nlohmann::json::array({0.0, 0.0, 0.0});
    triangle["V3D"]["velocityIdx"] = nlohmann::json::array({0.0, 0.0, 0.0});
    triangle["V3D"]["e1Idx"] = nlohmann::json::array({0.0, 0.0, 0.0});
    triangle["V3D"]["e2Idx"] = nlohmann::json::array({0.0, 0.0, 0.0});
    return triangle;
  }

  static bool isCarvedTunnel(const Point3& point, const CaveGenerationParameters& parameters) {
    const double mainX =
        std::sin(point.z * parameters.mainTunnelXFrequency) * parameters.mainTunnelXAmplitude;
    const double mainY =
        std::cos(point.z * parameters.mainTunnelYFrequency) * parameters.mainTunnelYOffset;
    if (std::sqrt((point.x - mainX) * (point.x - mainX)
                + (point.y - mainY) * (point.y - mainY)) < parameters.mainTunnelRadius) {
      return true;
    }

    const Point3 branchStart{mainX, mainY, parameters.branchStartZ};
    const Point3 branchEnd{
        mainX + parameters.branchEndOffsetX,
        mainY + parameters.branchEndOffsetY,
        parameters.branchEndZ
    };
    return distanceToSegment(point, branchStart, branchEnd) < parameters.branchTunnelRadius;
  }

  static void logProgress(const std::string& phase, std::size_t completed,
                          std::size_t total, std::size_t& nextPercent) {
    if (total == 0) {
      if (nextPercent <= 100) {
        SPDLOG_INFO("{}: 100% (sin trabajo)", phase);
        nextPercent = 110;
      }
      return;
    }

    const std::size_t currentPercent = completed == total
        ? 100
        : static_cast<std::size_t>(
              static_cast<long double>(completed) * 100.0L / total
          );
    while (nextPercent <= 100 && currentPercent >= nextPercent) {
      SPDLOG_INFO("{}: {}%", phase, nextPercent);
      nextPercent += 10;
    }
  }

  static void writeJsonFile(const std::filesystem::path& path,
                            const nlohmann::ordered_json& json,
                            const std::string& phase) {
    SPDLOG_INFO("Inicio de fase: {}", phase);
    if (!path.parent_path().empty()) {
      std::filesystem::create_directories(path.parent_path());
    }
    std::ofstream outputFile(path);
    if (!outputFile) {
      throw std::runtime_error("No se pudo abrir el JSON procedural para escritura: " + path.string());
    }

    const std::string serialized = json.dump(2) + '\n';
    const std::size_t chunkSize = std::max<std::size_t>(1, serialized.size() / 10);
    std::size_t nextPercent = 10;
    for (std::size_t offset = 0; offset < serialized.size();) {
      const std::size_t bytesToWrite =
          std::min(chunkSize, serialized.size() - offset);
      outputFile.write(serialized.data() + offset, static_cast<std::streamsize>(bytesToWrite));
      if (!outputFile) {
        throw std::runtime_error("No se pudo escribir el JSON procedural: " + path.string());
      }
      offset += bytesToWrite;
      if (offset == serialized.size()) {
        outputFile.flush();
        if (!outputFile) {
          throw std::runtime_error("No se pudo completar el JSON procedural: " + path.string());
        }
      }
      logProgress(phase, offset, serialized.size(), nextPercent);
    }
  }

  static bool solidAt(int x, int y, int z, const ValueNoise3D& noise,
               const CaveGenerationParameters& parameters) {
    if (x < 0 || x >= parameters.gridX
        || y < 0 || y >= parameters.gridY
        || z < 0 || z >= parameters.gridZ) {
      return false;
    }

    const Point3 point{
        static_cast<double>(x) - (parameters.gridX - 1) * 0.5,
        static_cast<double>(y) - (parameters.gridY - 1) * 0.5,
        static_cast<double>(z) - (parameters.gridZ - 1) * 0.5
    };
    if (isCarvedTunnel(point, parameters)) {
      return false;
    }

    const double density = fractalNoise(
        noise,
        point.x,
        point.y,
        point.z,
        parameters
    );
    return density >= parameters.solidThreshold;
  }

  static void appendSquare(nlohmann::ordered_json& triangles,
                    double x, double y, double z,
                    double axisX, double axisY, double axisZ, double angle,
                    const Point3& expectedNormal,
                    int sizeInVoxels,
                    const CaveGenerationParameters& parameters,
                    std::mt19937& modelRandom) {
    const double triangleScale =
        parameters.voxelSize * static_cast<double>(sizeInVoxels) * 0.5;
    const Quaternion faceRotation = quaternionFromAxisAngle(axisX, axisY, axisZ, angle);
    const Quaternion halfTurn = quaternionFromAxisAngle(0.0, 1.0, 0.0, std::acos(-1.0));
    const double diagonalAxis = std::sqrt(0.5);
    const Point3 faceNormal = rotateVector(faceRotation, {0.0, 1.0, 0.0});
    const Point3 targetNormal{
        -expectedNormal.x, -expectedNormal.y, -expectedNormal.z
    };
    const bool needsNormalFlip =
        faceNormal.x * targetNormal.x
      + faceNormal.y * targetNormal.y
      + faceNormal.z * targetNormal.z < 0.0;
    const Quaternion normalCorrection = needsNormalFlip
        ? quaternionFromAxisAngle(diagonalAxis, 0.0, diagonalAxis, std::acos(-1.0))
        : Quaternion{0.0, 0.0, 0.0, 1.0};
    std::uniform_int_distribution<std::size_t> modelDistribution(
        0, parameters.triangleModels.size() - 1
    );
    const std::string& model = parameters.triangleModels[modelDistribution(modelRandom)];
    triangles.push_back(makeTriangle(
        x, y, z, axisAngleFromQuaternion(multiply(faceRotation, normalCorrection)),
        triangleScale, model
    ));
    triangles.push_back(makeTriangle(
        x, y, z,
        axisAngleFromQuaternion(multiply(multiply(faceRotation, halfTurn), normalCorrection)),
        triangleScale, model
    ));
  }

  static std::size_t faceCellIndex(int row, int column, int columnCount) {
    return static_cast<std::size_t>(row) * static_cast<std::size_t>(columnCount)
        + static_cast<std::size_t>(column);
  }

  static bool maskContains(const std::vector<std::uint64_t>& mask, std::size_t cell) {
    return (mask[cell / 64] & (std::uint64_t{1} << (cell % 64))) != 0;
  }

  static void setMaskCell(std::vector<std::uint64_t>& mask, std::size_t cell) {
    mask[cell / 64] |= std::uint64_t{1} << (cell % 64);
  }

  static void clearMaskCell(std::vector<std::uint64_t>& mask, std::size_t cell) {
    mask[cell / 64] &= ~(std::uint64_t{1} << (cell % 64));
  }

  static std::string encodeMask(const std::vector<std::uint64_t>& mask) {
    std::string key;
    key.reserve(mask.size() * sizeof(std::uint64_t));
    for (const std::uint64_t word : mask) {
      key.append(reinterpret_cast<const char*>(&word), sizeof(word));
    }
    return key;
  }

  static std::size_t countMaskCells(const std::vector<std::uint64_t>& mask) {
    std::size_t count = 0;
    for (const std::uint64_t word : mask) {
      count += static_cast<std::size_t>(std::popcount(word));
    }
    return count;
  }

  static bool squareFits(const std::vector<std::uint64_t>& mask, int columnCount,
                         int row, int column, int size) {
    for (int squareRow = row; squareRow < row + size; ++squareRow) {
      for (int squareColumn = column; squareColumn < column + size; ++squareColumn) {
        if (!maskContains(mask, faceCellIndex(squareRow, squareColumn, columnCount))) {
          return false;
        }
      }
    }
    return true;
  }

  static void clearSquare(std::vector<std::uint64_t>& mask, int columnCount,
                          const SquareCandidate& square) {
    for (int row = square.row; row < square.row + square.size; ++row) {
      for (int column = square.column; column < square.column + square.size; ++column) {
        clearMaskCell(mask, faceCellIndex(row, column, columnCount));
      }
    }
  }

  template<typename Visitor>
  static std::size_t visitSquaresContaining(
      const std::vector<std::uint64_t>& mask, int rowCount, int columnCount,
      int targetRow, int targetColumn, Visitor&& visitor) {
    std::size_t count = 0;
    for (int size = std::min(rowCount, columnCount); size >= 1; --size) {
      const int firstRow = std::max(0, targetRow - size + 1);
      const int lastRow = std::min(targetRow, rowCount - size);
      const int firstColumn = std::max(0, targetColumn - size + 1);
      const int lastColumn = std::min(targetColumn, columnCount - size);
      for (int row = firstRow; row <= lastRow; ++row) {
        for (int column = firstColumn; column <= lastColumn; ++column) {
          if (squareFits(mask, columnCount, row, column, size)) {
            ++count;
            if (!visitor(SquareCandidate{row, column, size})) {
              return count;
            }
          }
        }
      }
    }
    return count;
  }

  static std::size_t countConnectedComponents(
      const std::vector<std::uint64_t>& mask, int rowCount, int columnCount) {
    std::vector<std::uint8_t> visited(
        static_cast<std::size_t>(rowCount) * static_cast<std::size_t>(columnCount), 0
    );
    std::vector<std::size_t> pending;
    std::size_t components = 0;
    for (int row = 0; row < rowCount; ++row) {
      for (int column = 0; column < columnCount; ++column) {
        const std::size_t start = faceCellIndex(row, column, columnCount);
        if (!maskContains(mask, start) || visited[start] != 0) {
          continue;
        }

        ++components;
        pending.clear();
        pending.push_back(start);
        visited[start] = 1;
        for (std::size_t cursor = 0; cursor < pending.size(); ++cursor) {
          const std::size_t cell = pending[cursor];
          const int currentRow = static_cast<int>(cell / static_cast<std::size_t>(columnCount));
          const int currentColumn = static_cast<int>(cell % static_cast<std::size_t>(columnCount));
          const std::array<std::pair<int, int>, 4> neighbors{{
              {currentRow - 1, currentColumn},
              {currentRow + 1, currentColumn},
              {currentRow, currentColumn - 1},
              {currentRow, currentColumn + 1}
          }};
          for (const auto& [neighborRow, neighborColumn] : neighbors) {
            if (neighborRow < 0 || neighborRow >= rowCount
                || neighborColumn < 0 || neighborColumn >= columnCount) {
              continue;
            }
            const std::size_t neighbor =
                faceCellIndex(neighborRow, neighborColumn, columnCount);
            if (maskContains(mask, neighbor) && visited[neighbor] == 0) {
              visited[neighbor] = 1;
              pending.push_back(neighbor);
            }
          }
        }
      }
    }
    return components;
  }

  static std::size_t squareCountLowerBound(
      const std::vector<std::uint64_t>& remaining, int rowCount, int columnCount) {
    const std::size_t cellCount = countMaskCells(remaining);
    if (cellCount == 0) {
      return 0;
    }

    std::vector<int> previous(static_cast<std::size_t>(columnCount) + 1, 0);
    std::vector<int> current(static_cast<std::size_t>(columnCount) + 1, 0);
    int largestSide = 0;
    for (int row = 1; row <= rowCount; ++row) {
      std::fill(current.begin(), current.end(), 0);
      for (int column = 1; column <= columnCount; ++column) {
        const std::size_t columnIndex = static_cast<std::size_t>(column);
        if (maskContains(remaining, faceCellIndex(row - 1, column - 1, columnCount))) {
          current[columnIndex] = 1 + std::min({
              current[columnIndex - 1], previous[columnIndex], previous[columnIndex - 1]
          });
          largestSide = std::max(largestSide, current[columnIndex]);
        }
      }
      previous.swap(current);
    }

    const std::size_t largestSquareArea =
        static_cast<std::size_t>(largestSide) * static_cast<std::size_t>(largestSide);
    const std::size_t areaBound = (cellCount + largestSquareArea - 1) / largestSquareArea;
    return std::max(areaBound, countConnectedComponents(remaining, rowCount, columnCount));
  }

  static SquareSolution greedySquareSolution(
      std::vector<std::uint64_t> remaining, int rowCount, int columnCount) {
    SquareSolution solution{0, SquareCandidate{0, 0, 0}};
    for (int row = 0; row < rowCount; ++row) {
      for (int column = 0; column < columnCount; ++column) {
        if (!maskContains(remaining, faceCellIndex(row, column, columnCount))) {
          continue;
        }
        const int maxSize = std::min(rowCount - row, columnCount - column);
        int size = maxSize;
        while (size > 1 && !squareFits(remaining, columnCount, row, column, size)) {
          --size;
        }
        const SquareCandidate square{row, column, size};
        if (solution.count == 0) {
          solution.firstSquare = square;
        }
        ++solution.count;
        clearSquare(remaining, columnCount, square);
      }
    }
    if (solution.count == 0) {
      solution.firstSquare = SquareCandidate{0, 0, 0};
    }
    return solution;
  }

  // Busca la particion exacta con candidatos perezosos y una cota voraz inicial.
  static SquareSolution solveSquarePartition(
      const std::vector<std::uint64_t>& remaining, int rowCount, int columnCount,
      std::unordered_map<std::string, SquareSolution>& memo) {
    const std::string key = encodeMask(remaining);
    const auto cached = memo.find(key);
    if (cached != memo.end()) {
      return cached->second;
    }

    if (countMaskCells(remaining) == 0) {
      const SquareSolution complete{0, SquareCandidate{0, 0, 0}};
      memo.emplace(key, complete);
      return complete;
    }

    int selectedRow = -1;
    int selectedColumn = -1;
    std::size_t fewestOptions = std::numeric_limits<std::size_t>::max();
    for (int row = 0; row < rowCount; ++row) {
      for (int column = 0; column < columnCount; ++column) {
        if (!maskContains(remaining, faceCellIndex(row, column, columnCount))) {
          continue;
        }
        const std::size_t options = visitSquaresContaining(
            remaining, rowCount, columnCount, row, column,
            [](const SquareCandidate&) { return true; }
        );
        if (options < fewestOptions) {
          selectedRow = row;
          selectedColumn = column;
          fewestOptions = options;
          if (fewestOptions == 1) {
            break;
          }
        }
      }
      if (fewestOptions == 1) {
        break;
      }
    }

    SquareSolution best = greedySquareSolution(remaining, rowCount, columnCount);
    const std::size_t lowerBound = squareCountLowerBound(remaining, rowCount, columnCount);
    if (best.count == lowerBound) {
      memo.emplace(key, best);
      return best;
    }

    std::vector<SquareCandidate> candidates;
    visitSquaresContaining(
        remaining, rowCount, columnCount, selectedRow, selectedColumn,
        [&candidates](const SquareCandidate& square) {
          candidates.push_back(square);
          return true;
        }
    );
    for (const SquareCandidate& candidate : candidates) {
      std::vector<std::uint64_t> nextRemaining = remaining;
      clearSquare(nextRemaining, columnCount, candidate);
      const std::size_t nextLowerBound =
          squareCountLowerBound(nextRemaining, rowCount, columnCount);
      if (nextLowerBound == std::numeric_limits<std::size_t>::max()
          || nextLowerBound >= best.count - 1) {
        continue;
      }

      const SquareSolution subSolution =
          solveSquarePartition(nextRemaining, rowCount, columnCount, memo);
      if (subSolution.count != std::numeric_limits<std::size_t>::max()
          && subSolution.count + 1 < best.count) {
        best = {subSolution.count + 1, candidate};
      }
      if (best.count == lowerBound) {
        break;
      }
    }

    memo.emplace(key, best);
    return best;
  }

  static std::vector<SquareCandidate> minimumSquarePartition(const FaceMask& face) {
    std::unordered_map<std::string, SquareSolution> memo;
    std::vector<std::uint64_t> remaining = face.words;
    const SquareSolution solution =
        solveSquarePartition(remaining, face.rows, face.columns, memo);
    std::vector<SquareCandidate> partition;
    while (countMaskCells(remaining) != 0) {
      const SquareSolution step =
          solveSquarePartition(remaining, face.rows, face.columns, memo);
      partition.push_back(step.firstSquare);
      clearSquare(remaining, face.columns, step.firstSquare);
    }
    if (partition.size() != solution.count) {
      throw std::runtime_error("La particion exacta de cuadrados no es consistente.");
    }
    return partition;
  }

  static std::vector<SquareCandidate> greedySquarePartition(const FaceMask& face) {
    std::vector<std::uint64_t> remaining = face.words;
    std::vector<SquareCandidate> partition;
    for (int row = 0; row < face.rows; ++row) {
      for (int column = 0; column < face.columns; ++column) {
        if (!maskContains(remaining, faceCellIndex(row, column, face.columns))) {
          continue;
        }
        int size = std::min(face.rows - row, face.columns - column);
        while (size > 1 && !squareFits(remaining, face.columns, row, column, size)) {
          --size;
        }
        const SquareCandidate square{row, column, size};
        partition.push_back(square);
        clearSquare(remaining, face.columns, square);
      }
    }
    return partition;
  }

  static std::vector<FaceComponent> splitFaceComponents(const FaceMask& face) {
    std::vector<std::uint8_t> visited(face.cellCount, 0);
    std::vector<std::size_t> pending;
    std::vector<FaceComponent> components;
    for (int row = 0; row < face.rows; ++row) {
      for (int column = 0; column < face.columns; ++column) {
        const std::size_t start = faceCellIndex(row, column, face.columns);
        if (!maskContains(face.words, start) || visited[start] != 0) {
          continue;
        }

        int minRow = row;
        int maxRow = row;
        int minColumn = column;
        int maxColumn = column;
        pending.clear();
        pending.push_back(start);
        visited[start] = 1;
        for (std::size_t cursor = 0; cursor < pending.size(); ++cursor) {
          const std::size_t cell = pending[cursor];
          const int currentRow = static_cast<int>(cell / static_cast<std::size_t>(face.columns));
          const int currentColumn = static_cast<int>(cell % static_cast<std::size_t>(face.columns));
          minRow = std::min(minRow, currentRow);
          maxRow = std::max(maxRow, currentRow);
          minColumn = std::min(minColumn, currentColumn);
          maxColumn = std::max(maxColumn, currentColumn);
          const std::array<std::pair<int, int>, 4> neighbors{{
              {currentRow - 1, currentColumn},
              {currentRow + 1, currentColumn},
              {currentRow, currentColumn - 1},
              {currentRow, currentColumn + 1}
          }};
          for (const auto& [neighborRow, neighborColumn] : neighbors) {
            if (neighborRow < 0 || neighborRow >= face.rows
                || neighborColumn < 0 || neighborColumn >= face.columns) {
              continue;
            }
            const std::size_t neighbor =
                faceCellIndex(neighborRow, neighborColumn, face.columns);
            if (maskContains(face.words, neighbor) && visited[neighbor] == 0) {
              visited[neighbor] = 1;
              pending.push_back(neighbor);
            }
          }
        }

        FaceComponent component{
            minRow, minColumn,
            FaceMask{
                maxRow - minRow + 1,
                maxColumn - minColumn + 1,
                static_cast<std::size_t>(maxRow - minRow + 1)
                    * static_cast<std::size_t>(maxColumn - minColumn + 1),
                {}
            }
        };
        component.cells.words.assign((component.cells.cellCount + 63) / 64, 0);
        for (const std::size_t cell : pending) {
          const int componentRow =
              static_cast<int>(cell / static_cast<std::size_t>(face.columns)) - minRow;
          const int componentColumn =
              static_cast<int>(cell % static_cast<std::size_t>(face.columns)) - minColumn;
          setMaskCell(
              component.cells.words,
              faceCellIndex(componentRow, componentColumn, component.cells.columns)
          );
        }
        components.push_back(std::move(component));
      }
    }
    return components;
  }

  static std::vector<SquareCandidate> partitionFaceCells(
      const FaceMask& face, const CaveGenerationParameters& parameters) {
    std::vector<SquareCandidate> partition;
    const std::vector<FaceComponent> components = splitFaceComponents(face);
    for (const FaceComponent& component : components) {
      const std::size_t componentCellCount = countMaskCells(component.cells.words);
      const bool exceedsExactLimit =
          componentCellCount > static_cast<std::size_t>(parameters.exactPartitionMaxCells);
      if (parameters.squarePartitionMode == "auto" && exceedsExactLimit) {
        SPDLOG_INFO(
            "Componente de superficie con {} celdas supera exactPartitionMaxCells={}."
            " Se usara la particion greedy.",
            componentCellCount, parameters.exactPartitionMaxCells
        );
      }
      const bool useExact = parameters.squarePartitionMode == "exact"
          || (parameters.squarePartitionMode == "auto"
              && !exceedsExactLimit);
      std::vector<SquareCandidate> componentPartition = useExact
          ? minimumSquarePartition(component.cells)
          : greedySquarePartition(component.cells);
      for (SquareCandidate& square : componentPartition) {
        square.row += component.rowOffset;
        square.column += component.columnOffset;
        partition.push_back(square);
      }
    }
    return partition;
  }

  static void addExposedFace(
      std::map<std::pair<int, int>, FaceMask>& faceGroups,
      int orientation, int plane, int rowCount, int columnCount, int row, int column) {
    FaceMask& face = faceGroups[{orientation, plane}];
    if (face.words.empty()) {
      face.rows = rowCount;
      face.columns = columnCount;
      face.cellCount =
          static_cast<std::size_t>(rowCount) * static_cast<std::size_t>(columnCount);
      face.words.assign((face.cellCount + 63) / 64, 0);
    }
    setMaskCell(face.words, faceCellIndex(row, column, columnCount));
  }

  static void appendFaceSquares(
        nlohmann::ordered_json& triangles, int orientation, int plane,
        const FaceMask& face,
        const CaveGenerationParameters& parameters,
        std::mt19937& modelRandom) {
    const std::vector<SquareCandidate> partition =
          partitionFaceCells(face, parameters);
    const double halfPi = std::acos(-1.0) * 0.5;
    const double voxelSize = parameters.voxelSize;
    for (const SquareCandidate& square : partition) {
        const double rowCenter =
            (square.row + (square.size - 1) * 0.5 - (face.rows - 1) * 0.5) * voxelSize;
        const double columnCenter =
            (square.column + (square.size - 1) * 0.5 - (face.columns - 1) * 0.5) * voxelSize;
        double x;
        double y;
        double z;
        double axisX;
        double axisY;
        double axisZ;
        double angle;
        Point3 expectedNormal;

        switch (orientation) {
          case 0:
          case 1:
            x = (plane - parameters.gridX * 0.5) * voxelSize;
            y = rowCenter;
            z = columnCenter;
            axisX = 0.0;
            axisY = 0.0;
            axisZ = 1.0;
            angle = orientation == 0 ? halfPi : -halfPi;
            expectedNormal = {orientation == 0 ? -1.0 : 1.0, 0.0, 0.0};
            break;
          case 2:
          case 3:
            x = rowCenter;
            y = (plane - parameters.gridY * 0.5) * voxelSize;
            z = columnCenter;
            axisX = orientation == 2 ? 1.0 : 0.0;
            axisY = orientation == 2 ? 0.0 : 1.0;
            axisZ = 0.0;
            angle = orientation == 2 ? std::acos(-1.0) : 0.0;
            expectedNormal = {0.0, orientation == 2 ? -1.0 : 1.0, 0.0};
            break;
          default:
            x = rowCenter;
            y = columnCenter;
            z = (plane - parameters.gridZ * 0.5) * voxelSize;
            axisX = 1.0;
            axisY = 0.0;
            axisZ = 0.0;
            angle = orientation == 4 ? halfPi : -halfPi;
            expectedNormal = {0.0, 0.0, orientation == 4 ? -1.0 : 1.0};
            break;
        }

        appendSquare(
            triangles, x, y, z, axisX, axisY, axisZ, angle,
            expectedNormal, square.size, parameters, modelRandom
        );
    }
  }

  public:
    static std::size_t generateProceduralPlatforms(
        const CaveGenerationParameters& parameters, std::uint32_t seed,
        const std::filesystem::path& platformsOutputPath,
        const std::filesystem::path& goalOutputPath) {
      validateTriangleModels(parameters);
      validateSquarePartitionSettings(parameters);
      const ValueNoise3D noise{seed};
      std::mt19937 modelRandom{seed};
      nlohmann::ordered_json triangles = nlohmann::ordered_json::array();
      std::map<std::pair<int, int>, FaceMask> faceGroups;
      const std::size_t gridX = static_cast<std::size_t>(std::max(parameters.gridX, 0));
      const std::size_t gridY = static_cast<std::size_t>(std::max(parameters.gridY, 0));
      const std::size_t gridZ = static_cast<std::size_t>(std::max(parameters.gridZ, 0));
      const std::size_t voxelCount =
          gridX * gridY * gridZ;
      std::vector<std::uint8_t> solidVoxels(voxelCount, 0);
      const auto voxelIndex = [gridX, gridY](int x, int y, int z) {
        return (static_cast<std::size_t>(z) * gridY + static_cast<std::size_t>(y)) * gridX
            + static_cast<std::size_t>(x);
      };

      const std::string densityPhase = "Evaluacion de solidez de voxeles";
      SPDLOG_INFO("Inicio de fase: {}", densityPhase);
      std::size_t processedVoxels = 0;
      std::size_t nextVoxelPercent = 10;
      for (int z = 0; z < parameters.gridZ; ++z) {
        for (int y = 0; y < parameters.gridY; ++y) {
          for (int x = 0; x < parameters.gridX; ++x) {
            solidVoxels[voxelIndex(x, y, z)] =
                static_cast<std::uint8_t>(solidAt(x, y, z, noise, parameters));
            ++processedVoxels;
            logProgress(densityPhase, processedVoxels, voxelCount, nextVoxelPercent);
          }
        }
      }
      logProgress(densityPhase, processedVoxels, voxelCount, nextVoxelPercent);

      const auto isSolid = [&solidVoxels, &voxelIndex, &parameters](
          int x, int y, int z) {
        if (x < 0 || x >= parameters.gridX
            || y < 0 || y >= parameters.gridY
            || z < 0 || z >= parameters.gridZ) {
          return false;
        }
        return solidVoxels[voxelIndex(x, y, z)] != 0;
      };

      const std::string voxelPhase = "Agrupacion de caras expuestas en mascaras";
      SPDLOG_INFO("Inicio de fase: {}", voxelPhase);
      processedVoxels = 0;
      nextVoxelPercent = 10;
      for (int z = 0; z < parameters.gridZ; ++z) {
        for (int y = 0; y < parameters.gridY; ++y) {
          for (int x = 0; x < parameters.gridX; ++x) {
            if (isSolid(x, y, z)) {
              if (!isSolid(x - 1, y, z)) {
                addExposedFace(faceGroups, 0, x, parameters.gridY, parameters.gridZ, y, z);
              }
              if (!isSolid(x + 1, y, z)) {
                addExposedFace(faceGroups, 1, x + 1, parameters.gridY, parameters.gridZ, y, z);
              }
              if (!isSolid(x, y - 1, z)) {
                addExposedFace(faceGroups, 2, y, parameters.gridX, parameters.gridZ, x, z);
              }
              if (!isSolid(x, y + 1, z)) {
                addExposedFace(faceGroups, 3, y + 1, parameters.gridX, parameters.gridZ, x, z);
              }
              if (!isSolid(x, y, z - 1)) {
                addExposedFace(faceGroups, 4, z, parameters.gridX, parameters.gridY, x, y);
              }
              if (!isSolid(x, y, z + 1)) {
                addExposedFace(faceGroups, 5, z + 1, parameters.gridX, parameters.gridY, x, y);
              }
            }
            ++processedVoxels;
            logProgress(voxelPhase, processedVoxels, voxelCount, nextVoxelPercent);
          }
        }
      }
      logProgress(voxelPhase, processedVoxels, voxelCount, nextVoxelPercent);

      const std::string partitionPhase = "Particion de componentes y emision de cuadrados";
      SPDLOG_INFO("Inicio de fase: {}", partitionPhase);
      std::size_t processedGroups = 0;
      std::size_t nextGroupPercent = 10;
      for (const auto& [planeKey, face] : faceGroups) {
        appendFaceSquares(
            triangles, planeKey.first, planeKey.second, face, parameters, modelRandom
        );
        ++processedGroups;
        logProgress(partitionPhase, processedGroups, faceGroups.size(), nextGroupPercent);
      }

      nlohmann::ordered_json output{
          {"factory", "EntitySetterFtry"},
          {"name", "zandbokz.diositovalues"},
          {"config", triangles}
      };

      const double goalZ = parameters.goalTunnelZ;
      const double goalX =
          (std::sin(goalZ * parameters.mainTunnelXFrequency) * parameters.mainTunnelXAmplitude
           + (parameters.gridX - 1) * 0.5) * parameters.voxelSize;
      const double goalY =
          (std::cos(goalZ * parameters.mainTunnelYFrequency) * parameters.mainTunnelYOffset
           + (parameters.gridY - 1) * 0.5) * parameters.voxelSize;
      nlohmann::ordered_json goalValues;
      goalValues["uint"]["gidIdx"] = nlohmann::json::array({"Cerebro"});
      goalValues["int"] = nlohmann::ordered_json::object();
      goalValues["double"]["radsIdx"] = nlohmann::json::array({-1.57});
      goalValues["double"]["scaleIdx"] = nlohmann::json::array({200.0});
      goalValues["float"]["sizeIdx"] = nlohmann::json::array({100.0});
      goalValues["V3D"]["positionIdx"] =
          nlohmann::json::array({
              goalX,
              goalY,
              (goalZ + (parameters.gridZ - 1) * 0.5) * parameters.voxelSize
          });
      goalValues["V3D"]["orientationIdx"] = nlohmann::json::array({1.0, 0.0, 0.0});
      goalValues["V3D"]["upwardsIdx"] = nlohmann::json::array({0.0, 1.0, 0.0});
      goalValues["V3D"]["velocityIdx"] = nlohmann::json::array({0.0, 0.0, 0.0});
      goalValues["V2D"] = nlohmann::ordered_json::object();

      nlohmann::ordered_json goalOutput{
          {"factory", "EntitySetterFtry"},
          {"name", "zandbokz.goalvalues"},
          {"config", nlohmann::ordered_json::array({goalValues})}
      };

      writeJsonFile(platformsOutputPath, output, "Escritura del JSON de plataformas");
      writeJsonFile(goalOutputPath, goalOutput, "Escritura del JSON del goal");

      SPDLOG_INFO("Generadas {} plataformas procedurales en {}.",
                   triangles.size(), platformsOutputPath.string());
      SPDLOG_INFO("Generado goal dentro de la caverna en {}.",
                   goalOutputPath.string());
      return triangles.size();
    }

};

} // namespace zandbokz

#endif  // ZANDBOKZ_ZANDBOKZ_GENERATOR_H_
