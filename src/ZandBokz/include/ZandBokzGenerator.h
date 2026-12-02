#ifndef ZANDBOKZ_ZANDBOKZ_GENERATOR_H_
#define ZANDBOKZ_ZANDBOKZ_GENERATOR_H_

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <random>
#include <set>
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
    validateTriangleModels(parameters);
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
    std::vector<std::size_t> cells;
  };

  struct SquareSolution {
    std::size_t count;
    std::size_t candidateIndex;
  };

  static void validateTriangleModels(const CaveGenerationParameters& parameters) {
    if (parameters.triangleModels.empty()
        || std::any_of(parameters.triangleModels.begin(), parameters.triangleModels.end(),
                       [](const std::string& model) { return model.empty(); })) {
      throw std::invalid_argument("triangleModels debe contener al menos un nombre de modelo.");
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

  static std::string encodeRemainingCells(const std::vector<std::uint8_t>& remaining) {
    std::string key;
    key.reserve(remaining.size());
    for (const std::uint8_t cell : remaining) {
        key.push_back(static_cast<char>(cell));
    }
    return key;
  }

  static std::size_t squareCountLowerBound(
      const std::vector<std::uint8_t>& remaining,
      const std::vector<SquareCandidate>& candidates) {
    std::size_t remainingCellCount = 0;
    for (const std::uint8_t cell : remaining) {
      remainingCellCount += static_cast<std::size_t>(cell != 0);
    }
    if (remainingCellCount == 0) {
      return 0;
    }

    std::size_t largestSquareArea = 0;
    for (const SquareCandidate& candidate : candidates) {
      const bool fits = std::all_of(
          candidate.cells.begin(), candidate.cells.end(),
          [&remaining](std::size_t cell) { return remaining[cell] != 0; }
      );
      if (fits) {
        largestSquareArea = std::max(largestSquareArea, candidate.cells.size());
      }
    }
    if (largestSquareArea == 0) {
      return std::numeric_limits<std::size_t>::max();
    }
    return (remainingCellCount + largestSquareArea - 1) / largestSquareArea;
  }

  static std::vector<SquareCandidate> buildSquareCandidates(
        const std::set<std::pair<int, int>>& faceCells, int rowCount, int columnCount,
        std::vector<std::uint8_t>& remaining,
        std::vector<std::vector<std::size_t>>& candidatesByCell) {
    const std::size_t cellCount =
          static_cast<std::size_t>(rowCount) * static_cast<std::size_t>(columnCount);
    remaining.assign(cellCount, 0);
    candidatesByCell.resize(cellCount);
    for (const auto& [row, column] : faceCells) {
        remaining[faceCellIndex(row, column, columnCount)] = 1;
    }

    std::vector<SquareCandidate> candidates;
    for (int size = std::min(rowCount, columnCount); size >= 1; --size) {
        for (int row = 0; row <= rowCount - size; ++row) {
          for (int column = 0; column <= columnCount - size; ++column) {
            SquareCandidate candidate{row, column, size, {}};
            bool isCovered = true;
            for (int squareRow = row; squareRow < row + size && isCovered; ++squareRow) {
              for (int squareColumn = column; squareColumn < column + size; ++squareColumn) {
                const std::size_t cell =
                    faceCellIndex(squareRow, squareColumn, columnCount);
                if (remaining[cell] == 0) {
                  isCovered = false;
                  break;
                }
                candidate.cells.push_back(cell);
              }
            }
            if (!isCovered) {
              continue;
            }

            const std::size_t candidateIndex = candidates.size();
            for (const std::size_t cell : candidate.cells) {
              candidatesByCell[cell].push_back(candidateIndex);
            }
            candidates.push_back(std::move(candidate));
          }
        }
    }
    return candidates;
  }

  // Busca la particion exacta minima, priorizando la celda con menos opciones.
  static SquareSolution solveSquarePartition(
        const std::vector<std::uint8_t>& remaining,
        const std::vector<SquareCandidate>& candidates,
        const std::vector<std::vector<std::size_t>>& candidatesByCell,
        std::unordered_map<std::string, SquareSolution>& memo) {
    const std::string key = encodeRemainingCells(remaining);
    const auto cached = memo.find(key);
    if (cached != memo.end()) {
        return cached->second;
    }

    const std::size_t noCandidate = std::numeric_limits<std::size_t>::max();
    std::size_t selectedCell = noCandidate;
    std::size_t fewestOptions = noCandidate;
    for (std::size_t cell = 0; cell < remaining.size(); ++cell) {
        if (remaining[cell] == 0) {
          continue;
        }

        std::size_t availableOptions = 0;
        for (const std::size_t candidateIndex : candidatesByCell[cell]) {
          const SquareCandidate& candidate = candidates[candidateIndex];
          const bool fits = std::all_of(
              candidate.cells.begin(), candidate.cells.end(),
              [&remaining](std::size_t candidateCell) {
                return remaining[candidateCell] != 0;
              }
          );
          if (fits) {
            ++availableOptions;
          }
        }
        if (availableOptions < fewestOptions) {
          selectedCell = cell;
          fewestOptions = availableOptions;
          if (fewestOptions == 1) {
            break;
          }
        }
    }

    if (selectedCell == noCandidate) {
        const SquareSolution complete{0, noCandidate};
        memo.emplace(key, complete);
        return complete;
    }
    if (fewestOptions == 0) {
        const SquareSolution impossible{noCandidate, noCandidate};
        memo.emplace(key, impossible);
        return impossible;
    }

    SquareSolution best{noCandidate, noCandidate};
    for (const std::size_t candidateIndex : candidatesByCell[selectedCell]) {
        const SquareCandidate& candidate = candidates[candidateIndex];
        const bool fits = std::all_of(
            candidate.cells.begin(), candidate.cells.end(),
            [&remaining](std::size_t candidateCell) {
              return remaining[candidateCell] != 0;
            }
        );
        if (!fits) {
          continue;
        }

        std::vector<std::uint8_t> nextRemaining = remaining;
        for (const std::size_t candidateCell : candidate.cells) {
          nextRemaining[candidateCell] = 0;
        }
        if (best.count != noCandidate) {
          const std::size_t lowerBound = squareCountLowerBound(nextRemaining, candidates);
          if (lowerBound == noCandidate || lowerBound >= best.count - 1) {
            continue;
          }
        }
        const SquareSolution subSolution =
            solveSquarePartition(nextRemaining, candidates, candidatesByCell, memo);
        if (subSolution.count != noCandidate && subSolution.count + 1 < best.count) {
          best = {subSolution.count + 1, candidateIndex};
        }
        if (best.count == 1) {
          break;
        }
    }

    memo.emplace(key, best);
    return best;
  }

  static std::vector<SquareCandidate> minimumSquarePartition(
        const std::set<std::pair<int, int>>& faceCells, int rowCount, int columnCount) {
    std::vector<std::uint8_t> remaining;
    std::vector<std::vector<std::size_t>> candidatesByCell;
    const std::vector<SquareCandidate> candidates = buildSquareCandidates(
          faceCells, rowCount, columnCount, remaining, candidatesByCell
    );
    std::unordered_map<std::string, SquareSolution> memo;
    const SquareSolution solution =
          solveSquarePartition(remaining, candidates, candidatesByCell, memo);
    if (solution.count == std::numeric_limits<std::size_t>::max()) {
        throw std::runtime_error("No se pudo particionar una superficie de la caverna.");
    }

    std::vector<SquareCandidate> partition;
    while (std::any_of(remaining.begin(), remaining.end(),
                         [](std::uint8_t cell) { return cell != 0; })) {
        const SquareSolution step = memo.at(encodeRemainingCells(remaining));
        const SquareCandidate& candidate = candidates.at(step.candidateIndex);
        partition.push_back(candidate);
        for (const std::size_t cell : candidate.cells) {
          remaining[cell] = 0;
        }
    }
    return partition;
  }

  static void addExposedFace(
        std::map<std::pair<int, int>, std::set<std::pair<int, int>>>& faceGroups,
        int orientation, int plane, int row, int column) {
    faceGroups[{orientation, plane}].insert({row, column});
  }

  static void appendFaceSquares(
        nlohmann::ordered_json& triangles, int orientation, int plane,
        const std::set<std::pair<int, int>>& faceCells,
        const CaveGenerationParameters& parameters,
        std::mt19937& modelRandom) {
    int rowCount;
    int columnCount;
    switch (orientation) {
        case 0:
        case 1:
          rowCount = parameters.gridY;
          columnCount = parameters.gridZ;
          break;
        case 2:
        case 3:
          rowCount = parameters.gridX;
          columnCount = parameters.gridZ;
          break;
        default:
          rowCount = parameters.gridX;
          columnCount = parameters.gridY;
          break;
    }

    const std::vector<SquareCandidate> partition =
          minimumSquarePartition(faceCells, rowCount, columnCount);
    const double halfPi = std::acos(-1.0) * 0.5;
    const double voxelSize = parameters.voxelSize;
    for (const SquareCandidate& square : partition) {
        const double rowCenter =
            (square.row + (square.size - 1) * 0.5 - (rowCount - 1) * 0.5) * voxelSize;
        const double columnCenter =
            (square.column + (square.size - 1) * 0.5 - (columnCount - 1) * 0.5) * voxelSize;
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
      const ValueNoise3D noise{seed};
      std::mt19937 modelRandom{seed};
      nlohmann::ordered_json triangles = nlohmann::ordered_json::array();
      std::map<std::pair<int, int>, std::set<std::pair<int, int>>> faceGroups;
      const std::size_t gridX = static_cast<std::size_t>(std::max(parameters.gridX, 0));
      const std::size_t gridY = static_cast<std::size_t>(std::max(parameters.gridY, 0));
      const std::size_t gridZ = static_cast<std::size_t>(std::max(parameters.gridZ, 0));
      const std::size_t voxelCount =
          gridX * gridY * gridZ;
      std::size_t processedVoxels = 0;
      std::size_t nextVoxelPercent = 10;

      const std::string voxelPhase = "Analisis de voxeles y agrupacion de caras";
      SPDLOG_INFO("Inicio de fase: {}", voxelPhase);
      for (int z = 0; z < parameters.gridZ; ++z) {
        for (int y = 0; y < parameters.gridY; ++y) {
          for (int x = 0; x < parameters.gridX; ++x) {
            if (solidAt(x, y, z, noise, parameters)) {
              if (!solidAt(x - 1, y, z, noise, parameters)) {
                addExposedFace(faceGroups, 0, x, y, z);
              }
              if (!solidAt(x + 1, y, z, noise, parameters)) {
                addExposedFace(faceGroups, 1, x + 1, y, z);
              }
              if (!solidAt(x, y - 1, z, noise, parameters)) {
                addExposedFace(faceGroups, 2, y, x, z);
              }
              if (!solidAt(x, y + 1, z, noise, parameters)) {
                addExposedFace(faceGroups, 3, y + 1, x, z);
              }
              if (!solidAt(x, y, z - 1, noise, parameters)) {
                addExposedFace(faceGroups, 4, z, x, y);
              }
              if (!solidAt(x, y, z + 1, noise, parameters)) {
                addExposedFace(faceGroups, 5, z + 1, x, y);
              }
            }
            ++processedVoxels;
            logProgress(voxelPhase, processedVoxels, voxelCount, nextVoxelPercent);
          }
        }
      }
      logProgress(voxelPhase, processedVoxels, voxelCount, nextVoxelPercent);

      const std::string partitionPhase = "Particion exacta y emision de cuadrados";
      SPDLOG_INFO("Inicio de fase: {}", partitionPhase);
      std::size_t processedGroups = 0;
      std::size_t nextGroupPercent = 10;
      for (const auto& [planeKey, faceCells] : faceGroups) {
        appendFaceSquares(
            triangles, planeKey.first, planeKey.second, faceCells, parameters, modelRandom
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
