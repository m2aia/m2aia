/*===================================================================

MSI applications for interactive analysis in MITK (M2aia)

Copyright (c) Jonas Cordes.

All rights reserved.

This software is distributed WITHOUT ANY WARRANTY; without
even the implied warranty of MERCHANTABILITY or FITNESS FOR
A PARTICULAR PURPOSE.

See LICENSE.txt or https://www.github.com/jtfcordes/m2aia for details.

===================================================================*/
#define BOOST_TIMER_ENABLE_DEPRECATED
#include <Poco/SHA1Engine.h>
#include <boost/progress.hpp>
#include <boost/uuid/uuid_generators.hpp>
#include <boost/uuid/uuid_io.hpp>
#include <itkMath.h>
#include <itksys/Directory.hxx>
#include <itksys/SystemTools.hxx>
#include <m2CoreCommon.h>
#include <m2ImzMLEngine.h>
#include <m2ImzMLImageIO.h>
#include <m2ImzMLParser.h>
#include <m2Timer.h>
#include <mitkCoreServices.h>
#include <mitkIOUtil.h>
#include <mitkIPreferences.h>
#include <mitkIPreferencesService.h>
#include <mitkImagePixelReadAccessor.h>
#include <mitkImagePixelWriteAccessor.h>
#include <mitkLocaleSwitch.h>
#include <mitkImageCast.h>
#include <signal/m2PeakDetection.h>
#include <signal/m2Pooling.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <set>
#include <vector>
#include <limits>
#include <sstream>

template <class ConversionType, class ItFirst, class ItLast, class OStreamType>
void writeData(ItFirst itFirst, ItLast itLast, OStreamType &os)
{
  std::for_each(itFirst,
                itLast,
                [&os](const auto &v)
                {
                  const ConversionType c(v);
                  os.write((char *)(&c), sizeof(ConversionType));
                });
}

namespace m2
{
  namespace
  {
    struct ImzMLAssociatedPaths
    {
      std::string legacyBase;
      std::string sidecarBase;
      std::string sidecarDir;
      std::string fileStem;
    };

    std::string EscapeXmlAttribute(const std::string &value)
    {
      std::string escaped;
      escaped.reserve(value.size());
      for (const auto c : value)
      {
        switch (c)
        {
          case '&': escaped += "&amp;"; break;
          case '<': escaped += "&lt;"; break;
          case '>': escaped += "&gt;"; break;
          case '"': escaped += "&quot;"; break;
          case '\'': escaped += "&apos;"; break;
          default: escaped.push_back(c); break;
        }
      }
      return escaped;
    }

    bool ExtractAttributeValue(const std::string &line, const std::string &attribute, std::string &value)
    {
      const std::string key = attribute + "=\"";
      const auto pos = line.find(key);
      if (pos == std::string::npos)
        return false;
      const auto start = pos + key.size();
      const auto end = line.find('"', start);
      if (end == std::string::npos)
        return false;
      value.assign(line.data() + start, end - start);
      return true;
    }

    std::string ReplaceAttributeValue(const std::string &line, const std::string &attribute, const std::string &newValue)
    {
      const std::string key = attribute + "=\"";
      const auto pos = line.find(key);
      if (pos == std::string::npos)
        return line;
      const auto start = pos + key.size();
      const auto end = line.find('"', start);
      if (end == std::string::npos)
        return line;
      std::string copy = line;
      copy.replace(start, end - start, newValue);
      return copy;
    }

    std::string FormatDouble(double value)
    {
      std::ostringstream oss;
      oss << std::setprecision(std::numeric_limits<double>::digits10 + 1) << value;
      return oss.str();
    }

    // std::string GetPropertyAsString(const m2::ImzMLSpectrumImage *image, const std::string &propertyName, const std::string &fallback = "")
    // {
    //   if (auto property = image->GetProperty(propertyName.c_str()))
    //     return property->GetValueAsString();
    //   return fallback;
    // }

    bool PatchImzMLMetadata(const std::string &imzmlPath, const m2::ImzMLSpectrumImage *image)
    {
      std::ifstream in(imzmlPath);
      if (!in)
        return false;

      const std::string tempPath = imzmlPath + ".tmp";
      std::ofstream out(tempPath);
      if (!out)
      {
        in.close();
        return false;
      }

      bool hasOriginalDirectionMatrix = false;
      bool hasOriginalOffsetX = false;
      bool hasOriginalOffsetY = false;
      {
        std::ifstream check(imzmlPath);
        std::string checkLine;
        while (std::getline(check, checkLine))
        {
          if (!hasOriginalDirectionMatrix && checkLine.find("userParam") != std::string::npos && checkLine.find("name=\"original direction matrix\"") != std::string::npos)
          {
            hasOriginalDirectionMatrix = true;
          }
          else if (!hasOriginalOffsetX && checkLine.find("userParam") != std::string::npos && checkLine.find("name=\"original absolute position offset x\"") != std::string::npos)
          {
            hasOriginalOffsetX = true;
          }
          else if (!hasOriginalOffsetY && checkLine.find("userParam") != std::string::npos && checkLine.find("name=\"original absolute position offset y\"") != std::string::npos)
          {
            hasOriginalOffsetY = true;
          }
          if (hasOriginalDirectionMatrix && hasOriginalOffsetX && hasOriginalOffsetY)
            break;
        }
      }

      std::string newDirectionMatrix;
      if (auto geometry = image->GetGeometry())
      {
        const auto *vtkMatrix = geometry->GetVtkMatrix();
        if (vtkMatrix)
        {
          // The vtk matrix is the index-to-world matrix (direction * spacing). The imzML
          // "direction matrix" is read back as a pure ITK direction (spacing is applied
          // separately from the pixel size), so the spacing has to be divided out here.
          const auto spacing = geometry->GetSpacing();
          std::ostringstream dirStream;
          dirStream << std::setprecision(std::numeric_limits<double>::digits10 + 1);
          for (unsigned int row = 0; row < 3; ++row)
          {
            for (unsigned int col = 0; col < 3; ++col)
            {
              if (row != 0 || col != 0)
                dirStream << ' ';
              const double s = spacing[col] != 0.0 ? spacing[col] : 1.0;
              dirStream << vtkMatrix->GetElement(row, col) / s;
            }
          }
          newDirectionMatrix = dirStream.str();
        }
        else
        {
          newDirectionMatrix = "1 0 0 0 1 0 0 0 1";
        }
      }
      else
      {
        newDirectionMatrix = "1 0 0 0 1 0 0 0 1";
      }
      const std::string newOffsetX = FormatDouble(m2::MilliMeterToMicroMeter(image->GetGeometry()->GetOrigin()[0]));
      const std::string newOffsetY = FormatDouble(m2::MilliMeterToMicroMeter(image->GetGeometry()->GetOrigin()[1]));

      bool patchedDirectionMatrix = false;
      bool patchedOffsetX = false;
      bool patchedOffsetY = false;
      std::string line;

      while (std::getline(in, line))
      {
        std::string outputLine = line;

        if (!patchedDirectionMatrix && line.find("userParam") != std::string::npos && line.find("name=\"direction matrix\"") != std::string::npos)
        {
          std::string originalValue;
          ExtractAttributeValue(line, "value", originalValue);
          outputLine = ReplaceAttributeValue(line, "value", newDirectionMatrix);
          out << outputLine << "\n";
          if (!hasOriginalDirectionMatrix)
          {
            out << "      <userParam name=\"original direction matrix\" value=\"" << EscapeXmlAttribute(originalValue) << "\" type=\"xsd:string\"/>\n";
          }
          patchedDirectionMatrix = true;
          continue;
        }

        if (!patchedOffsetX && line.find("cvParam") != std::string::npos && line.find("IMS:1000053") != std::string::npos && line.find("name=\"absolute position offset x\"") != std::string::npos)
        {
          std::string originalValue;
          ExtractAttributeValue(line, "value", originalValue);
          outputLine = ReplaceAttributeValue(line, "value", newOffsetX);
          MITK_INFO << "[PatchImzMLMetadata] offset x: file=" << originalValue << " µm  ->  new=" << newOffsetX << " µm"
                    << "  (property was " << image->GetPropertyValue<double>("[IMS:1000053] absolute position offset x") << " mm)";
          out << outputLine << "\n";
          if (!hasOriginalOffsetX)
          {
            out << "      <userParam name=\"original absolute position offset x\" value=\"" << EscapeXmlAttribute(originalValue) << "\" type=\"xsd:string\"/>\n";
          }
          patchedOffsetX = true;
          continue;
        }

        if (!patchedOffsetY && line.find("cvParam") != std::string::npos && line.find("IMS:1000054") != std::string::npos && line.find("name=\"absolute position offset y\"") != std::string::npos)
        {
          std::string originalValue;
          ExtractAttributeValue(line, "value", originalValue);
          outputLine = ReplaceAttributeValue(line, "value", newOffsetY);
          MITK_INFO << "[PatchImzMLMetadata] offset y: file=" << originalValue << " µm  ->  new=" << newOffsetY << " µm"
                    << "  (property was " << image->GetPropertyValue<double>("[IMS:1000054] absolute position offset y") << " mm)";
          out << outputLine << "\n";
          if (!hasOriginalOffsetY)
          {
            out << "      <userParam name=\"original absolute position offset y\" value=\"" << EscapeXmlAttribute(originalValue) << "\" type=\"xsd:string\"/>\n";
          }
          patchedOffsetY = true;
          continue;
        }

        // Geometry entries missing in the source file are added to the scan settings
        if (line.find("</scanSettings>") != std::string::npos)
        {
          const std::string indent = "      ";
          if (!patchedOffsetX)
          {
            out << indent << "<cvParam cvRef=\"IMS\" accession=\"IMS:1000053\" name=\"absolute position offset x\" value=\""
                << newOffsetX << "\" unitCvRef=\"UO\" unitAccession=\"UO:0000017\" unitName=\"micrometer\"/>\n";
            patchedOffsetX = true;
          }
          if (!patchedOffsetY)
          {
            out << indent << "<cvParam cvRef=\"IMS\" accession=\"IMS:1000054\" name=\"absolute position offset y\" value=\""
                << newOffsetY << "\" unitCvRef=\"UO\" unitAccession=\"UO:0000017\" unitName=\"micrometer\"/>\n";
            patchedOffsetY = true;
          }
          if (!patchedDirectionMatrix)
          {
            out << indent << "<userParam name=\"direction matrix\" value=\"" << newDirectionMatrix
                << "\" type=\"xsd:string\"/>\n";
            patchedDirectionMatrix = true;
          }
        }

        out << outputLine << "\n";
      }

      in.close();
      out.close();

      if (patchedDirectionMatrix || patchedOffsetX || patchedOffsetY)
      {
        if (std::rename(tempPath.c_str(), imzmlPath.c_str()) != 0)
        {
          itksys::SystemTools::CopyFileAlways(tempPath, imzmlPath);
          itksys::SystemTools::RemoveFile(tempPath);
        }
        return true;
      }

      itksys::SystemTools::RemoveFile(tempPath);
      return false;
    }

    ImzMLAssociatedPaths BuildAssociatedPaths(const std::string &imzmlPath)
    {
      const std::string parentDir = itksys::SystemTools::GetParentDirectory(imzmlPath);
      const std::string stem = itksys::SystemTools::GetFilenameWithoutExtension(imzmlPath);
      const std::string legacyBase = parentDir + "/" + stem;
      const std::string sidecarDir = legacyBase;
      const std::string sidecarBase = sidecarDir + "/" + stem;
      return {legacyBase, sidecarBase, sidecarDir, stem};
    }

    std::string PreferSidecarThenLegacy(const std::string &sidecarPath, const std::string &legacyPath)
    {
      if (itksys::SystemTools::FileExists(sidecarPath))
        return sidecarPath;
      return legacyPath;
    }

    bool ReadFileToString(const std::string &path, std::string &content)
    {
      std::ifstream in(path, std::ios::binary);
      if (!in)
        return false;
      std::ostringstream ss;
      ss << in.rdbuf();
      content = ss.str();
      return static_cast<bool>(in) || in.eof();
    }

    bool WriteStringToFile(const std::string &path, const std::string &content)
    {
      const std::string tempPath = path + ".tmp";
      {
        std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);
        if (!out)
          return false;
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        if (!out)
          return false;
      }
      itksys::SystemTools::RemoveFile(path);
      if (std::rename(tempPath.c_str(), path.c_str()) != 0)
      {
        itksys::SystemTools::CopyFileAlways(tempPath, path);
        itksys::SystemTools::RemoveFile(tempPath);
      }
      return true;
    }

    std::string Trim(const std::string &s)
    {
      const auto b = s.find_first_not_of(" \t\r");
      if (b == std::string::npos)
        return {};
      const auto e = s.find_last_not_of(" \t\r");
      return s.substr(b, e - b + 1);
    }

    /**
     * Rewrites the geometry fields (space, space origin, space directions) of an
     * attached-header NRRD so that it matches the given geometry. Everything else
     * (custom key/value pairs such as MITK label metadata, encoding and the data
     * payload) is copied unchanged. Returns false if the file is not a NRRD with
     * three spatial axes matching the image dimensions; the caller then falls back
     * to a plain copy.
     */
    bool WriteNrrdWithGeometry(const std::string &srcPath,
                               const std::string &dstPath,
                               const mitk::BaseGeometry *geometry,
                               const std::vector<std::array<unsigned int, 3>> &acceptedDims)
    {
      std::string content;
      if (!ReadFileToString(srcPath, content) || content.compare(0, 4, "NRRD") != 0)
        return false;

      // Header ends at the first empty line; the (possibly compressed) payload follows verbatim.
      std::size_t headerEnd = std::string::npos, payloadStart = std::string::npos;
      if ((headerEnd = content.find("\n\n")) != std::string::npos)
        payloadStart = headerEnd + 2;
      else if ((headerEnd = content.find("\r\n\r\n")) != std::string::npos)
        payloadStart = headerEnd + 4;
      else
        return false;

      std::vector<std::string> lines;
      {
        std::istringstream hs(content.substr(0, headerEnd));
        std::string l;
        while (std::getline(hs, l))
          lines.push_back(Trim(l));
      }

      std::vector<std::string> sizes, directions;
      for (const auto &l : lines)
      {
        if (l.rfind("#", 0) == 0)
          continue;
        const auto colon = l.find(": ");
        if (colon == std::string::npos || l.find(":=") != std::string::npos)
          continue;
        const auto key = l.substr(0, colon);
        std::istringstream vs(l.substr(colon + 2));
        std::vector<std::string> tokens;
        for (std::string t; vs >> t;)
          tokens.push_back(t);
        if (key == "sizes")
          sizes = tokens;
        else if (key == "space directions")
          directions = tokens;
      }

      if (sizes.empty() || sizes.size() != directions.size())
        return false;

      std::vector<unsigned int> spatialSizes;
      for (std::size_t i = 0; i < sizes.size(); ++i)
        if (directions[i] != "none")
          spatialSizes.push_back(static_cast<unsigned int>(std::stoul(sizes[i])));

      const bool sizeMatches =
        spatialSizes.size() == 3 &&
        std::any_of(acceptedDims.begin(), acceptedDims.end(), [&](const std::array<unsigned int, 3> &d) {
          return spatialSizes[0] == d[0] && spatialSizes[1] == d[1] && spatialSizes[2] == d[2];
        });
      if (!sizeMatches)
      {
        MITK_WARN << "[ImzMLImageIO::Write] Sidecar dimensions do not match the imzML image, geometry not updated: "
                  << srcPath;
        return false;
      }

      const auto *m = geometry->GetVtkMatrix();
      const auto origin = geometry->GetOrigin();
      const auto vec = [](double a, double b, double c) {
        return "(" + FormatDouble(a) + "," + FormatDouble(b) + "," + FormatDouble(c) + ")";
      };

      std::string newDirections;
      for (std::size_t i = 0, axis = 0; i < directions.size(); ++i)
      {
        if (i)
          newDirections += ' ';
        if (directions[i] == "none")
          newDirections += "none";
        else
        {
          newDirections += vec(m->GetElement(0, axis), m->GetElement(1, axis), m->GetElement(2, axis));
          ++axis;
        }
      }

      std::ostringstream header;
      bool wroteOrigin = false;
      for (const auto &l : lines)
      {
        if (l.rfind("space dimension:", 0) == 0)
          continue; // mutually exclusive with "space:"; we always write an LPS space below
        if (l.rfind("space:", 0) == 0)
        {
          header << "space: left-posterior-superior\n";
          continue;
        }
        if (l.rfind("space origin:", 0) == 0)
        {
          header << "space origin: " << vec(origin[0], origin[1], origin[2]) << "\n";
          wroteOrigin = true;
          continue;
        }
        if (l.rfind("space directions:", 0) == 0)
        {
          header << "space directions: " << newDirections << "\n";
          if (!wroteOrigin && std::none_of(lines.begin(), lines.end(), [](const std::string &x) {
                return x.rfind("space origin:", 0) == 0;
              }))
          {
            header << "space origin: " << vec(origin[0], origin[1], origin[2]) << "\n";
            wroteOrigin = true;
          }
          continue;
        }
        header << l << "\n";
      }
      header << "\n";

      if (!WriteStringToFile(dstPath, header.str() + content.substr(payloadStart)))
        return false;
      return true;
    }

    /**
     * Collects the files associated with an imzML (masks, normalization images,
     * label images, shift images, point sets, ...). A file belongs to the imzML
     * with stem S if its name is "S.<suffix>" or "S-<suffix>". Files that belong to
     * a different imzML sharing the prefix (e.g. "S.part.imzML") are skipped.
     */
    std::vector<std::string> FindAssociatedSuffixes(const std::string &dir, const std::string &stem)
    {
      std::vector<std::string> suffixes;
      itksys::Directory directory;
      if (!itksys::SystemTools::FileIsDirectory(dir) || !directory.Load(dir))
        return suffixes;

      for (unsigned long i = 0; i < directory.GetNumberOfFiles(); ++i)
      {
        const std::string name = directory.GetFile(i);
        if (name.size() <= stem.size() || name.compare(0, stem.size(), stem) != 0)
          continue;
        const std::string suffix = name.substr(stem.size());
        if (suffix[0] != '.' && suffix[0] != '-')
          continue;
        if (itksys::SystemTools::FileIsDirectory(dir + "/" + name))
          continue;

        // image sidecars (masks, normalization, labels, shift images, ...) and point sets
        const std::string lower = itksys::SystemTools::LowerCase(suffix);
        const auto endsWith = [&lower](const std::string &ext) {
          return lower.size() >= ext.size() && lower.compare(lower.size() - ext.size(), ext.size(), ext) == 0;
        };
        if (!endsWith(".nrrd") && !endsWith(".mps"))
          continue;

        // "S.part.TIC.nrrd" belongs to "S.part.imzML" if that exists
        if (suffix[0] == '.')
        {
          const auto next = suffix.find('.', 1);
          if (next != std::string::npos)
          {
            const std::string otherStem = dir + "/" + stem + suffix.substr(0, next);
            if (itksys::SystemTools::FileExists(otherStem + ".imzML") ||
                itksys::SystemTools::FileExists(otherStem + ".imzml"))
              continue;
          }
        }
        suffixes.push_back(suffix);
      }
      return suffixes;
    }
  }

  ImzMLImageIO::ImzMLImageIO() : AbstractFileIO(mitk::Image::GetStaticNameOfClass(), IMZML_MIMETYPE(), "imzML Image")
  {
    AbstractFileWriter::SetRanking(1);
    AbstractFileReader::SetRanking(10);
    this->RegisterService();
  }

  mitk::IFileIO::ConfidenceLevel ImzMLImageIO::GetWriterConfidenceLevel() const
  {
    

    auto input1 = dynamic_cast<const m2::ImzMLSpectrumImage *>(this->GetInput());
    auto input2 = dynamic_cast<const m2::SpectrumImageStack *>(this->GetInput());
    if (input1 || input2)
    {
      return Supported;
    }
    else
      return Unsupported;
  }

  std::string ImzMLImageIO::GetNamedOutputPath(std::string parentPathWithExtension, std::string newExtension) const
  {

    const auto path = itksys::SystemTools::GetParentDirectory(parentPathWithExtension);
    const std::string ibdOutPath = path + "/" + itksys::SystemTools::GetFilenameWithoutExtension(parentPathWithExtension) + newExtension;

    return itksys::SystemTools::ConvertToOutputPath(ibdOutPath);
  }

  std::string ImzMLImageIO::GetImzMLOutputPath() const
  {
    auto outFile = this->GetOutputLocation();
    return itksys::SystemTools::ConvertToOutputPath(outFile);
  }

  /*if (any(input->GetExportMode() & ImzMLFormatType::ContinuousCentroid))
  {
    std::vector<double> is;
    auto mzIt = std::cbegin(mzs); // mzs contains already masked mzs
    for (const auto &i : maskIndices)
    {
      double mz = *mzIt++;
      if (input->GetMassPickingTolerance() != 0.0)
      {
        auto iLower = std::lower_bound(mzs.begin(), mzs.end(), mz - input->GetMassPickingTolerance() * 10e-6);
        auto iUpper = std::upper_bound(mzs.begin(), mzs.end(), mz + input->GetMassPickingTolerance() * 10e-6);
        auto s = std::next(std::begin(ints), std::distance(mzs.begin(), iLower));
        auto e = std::next(s, std::distance(iLower, iUpper));
        double val = 0;
        switch (input->GetIonImageGrabStrategy())
        {
        case m2::IonImageGrabStrategyType::Sum:
          val = std::accumulate(s, e, double(0));
          break;
        case m2::IonImageGrabStrategyType::Mean:
          val = std::accumulate(s, e, double(0)) / double(std::distance(s, e));
          break;
        case m2::IonImageGrabStrategyType::Maximum:
          val = *std::max_element(s, e);
          break;
        case m2::IonImageGrabStrategyType::Median:
        {
          const unsigned int _N = std::distance(s, e);
          double median = 0;
          if ((_N % 2) == 0)
          {
            std::nth_element(s, s + _N * 0.5, e);
            std::nth_element(s, s + _N * 0.5 + 1, e);
            median = 0.5 * (*std::next(s, _N * 0.5) + *std::next(s, _N * 0.5 + 1));
          }
          else
          {
            std::nth_element(s, s + ((_N + 1) * 0.5), e);
            median = 0.5 * (*std::next(s, _N * 0.5) + *std::next(s, _N * 0.5 + 1));
          }
          val = median;
          break;
        }
        }
        is.push_back(val);
      }
      else
      {
        is.push_back(ints[i + input->GetConstantOffset()]);
      }
    }
    ints = std::move(is);
  }
  */


  void ImzMLImageIO::Write()
  {
    mitk::LocaleSwitch localeSwitch("C");
    ValidateOutputLocation();

    if (const auto input = dynamic_cast<const m2::ImzMLSpectrumImage *>(this->GetInput()))
    {
      const std::string srcImzML = input->GetImzMLDataPath();
      if (!itksys::SystemTools::FileExists(srcImzML))
      {
        mitkThrow() << "[ImzMLImageIO::Write] Source imzML file does not exist: " << srcImzML;
        }

      const std::string dstImzML = GetImzMLOutputPath();
      
      // Copy .imzML
      MITK_INFO << "[ImzMLImageIO::Write] Copy: " << srcImzML << " -> " << dstImzML;
      itksys::SystemTools::CopyFileAlways(srcImzML, dstImzML);
      PatchImzMLMetadata(dstImzML, input);

      const std::string srcIbd = input->GetBinaryDataPath();
      if (itksys::SystemTools::FileExists(srcIbd))
      {
        const std::string dstIbd = GetNamedOutputPath(dstImzML, ".ibd"); 
        MITK_INFO << "[ImzMLImageIO::Write] Copy: " << srcIbd << " -> " << dstIbd;
        itksys::SystemTools::CopyFileAlways(srcIbd, dstIbd);
        }

      // Copy associated (sidecar) files. Both layouts used by the reader are supported:
      //   legacy:  <dir>/<stem><suffix>
      //   sidecar: <dir>/<stem>/<stem><suffix>
      // The layout of the source is mirrored at the destination. Image sidecars (.nrrd)
      // get the geometry of the written imzML (origin, spacing, direction), so they stay
      // aligned with it when the image geometry was changed (e.g. by registration).
      const auto src = BuildAssociatedPaths(srcImzML);
      const auto dst = BuildAssociatedPaths(dstImzML);
      const auto *geometry = input->GetGeometry();
      // Sidecars may follow the loaded (cropped to valid pixels) size or the size given in the imzML header.
      std::vector<std::array<unsigned int, 3>> dims = {{input->GetDimension(0), input->GetDimension(1), input->GetDimension(2)}};
      {
        const auto hx = input->GetProperty("(original imzML value) [IMS:1000042] max count of pixels x");
        const auto hy = input->GetProperty("(original imzML value) [IMS:1000043] max count of pixels y");
        if (hx && hy)
          dims.push_back({input->GetPropertyValue<unsigned>("(original imzML value) [IMS:1000042] max count of pixels x"),
                          input->GetPropertyValue<unsigned>("(original imzML value) [IMS:1000043] max count of pixels y"),
                          input->GetDimension(2)});
      }

      // The point set the reader attached to the image (see LoadAssociatedData). It is moved
      // together with the image in the application, so the in-memory version is written instead
      // of the file; the .mps format stores the point set geometry, which carries the move.
      const std::string loadedPointsFile = PreferSidecarThenLegacy(src.sidecarBase + ".mps", src.legacyBase + ".mps");
      const auto points = input->GetPoints();

      const auto writeAssociated = [&](const std::string &srcFile, const std::string &dstFile)
      {
        const std::string lower = itksys::SystemTools::LowerCase(srcFile);
        const bool isNrrd = lower.size() > 5 && lower.compare(lower.size() - 5, 5, ".nrrd") == 0;
        if (isNrrd && geometry && WriteNrrdWithGeometry(srcFile, dstFile, geometry, dims))
        {
          MITK_INFO << "[ImzMLImageIO::Write] Copy (geometry aligned): " << srcFile << " -> " << dstFile;
          return;
        }
        if (points.IsNotNull() && itksys::SystemTools::SameFile(srcFile, loadedPointsFile))
        {
          MITK_INFO << "[ImzMLImageIO::Write] Write current point set: " << srcFile << " -> " << dstFile;
          mitk::IOUtil::Save(points, dstFile);
          return;
        }
        if (itksys::SystemTools::SameFile(srcFile, dstFile))
          return;
        if (lower.size() > 4 && lower.compare(lower.size() - 4, 4, ".mps") == 0)
          MITK_WARN << "[ImzMLImageIO::Write] Point set copied unchanged (world coordinates are not re-mapped): " << srcFile;
        MITK_INFO << "[ImzMLImageIO::Write] Copy: " << srcFile << " -> " << dstFile;
        itksys::SystemTools::CopyFileAlways(srcFile, dstFile);
      };

      std::set<std::string> handledSuffixes;
      for (const auto &suffix : FindAssociatedSuffixes(src.sidecarDir, src.fileStem))
      {
        itksys::SystemTools::MakeDirectory(dst.sidecarDir);
        writeAssociated(src.sidecarBase + suffix, dst.sidecarBase + suffix);
        handledSuffixes.insert(suffix);
      }

      const std::string srcDir = itksys::SystemTools::GetParentDirectory(srcImzML);
      for (const auto &suffix : FindAssociatedSuffixes(srcDir, src.fileStem))
      {
        if (handledSuffixes.count(suffix)) // the reader prefers the sidecar directory
          continue;
        writeAssociated(src.legacyBase + suffix, dst.legacyBase + suffix);
      }
    }

  } // namespace mitk

  mitk::IFileIO::ConfidenceLevel ImzMLImageIO::GetReaderConfidenceLevel() const
  {
    if (AbstractFileIO::GetReaderConfidenceLevel() == Unsupported)
      return Unsupported;
    return Supported;
  }


  std::vector<mitk::BaseData::Pointer> ImzMLImageIO::DoRead()
  {
    std::string mzGroupId, intGroupId;
    m2::ImzMLSpectrumImage::Pointer object = m2::ImzMLSpectrumImage::New();
    bool verboseOutput = false;
    if (auto *preferencesService = mitk::CoreServices::GetPreferencesService())
      if (auto *preferences = preferencesService->GetSystemPreferences())
        verboseOutput = preferences->GetBool("m2aia.spectrumimage.verbose_output", false);
    object->SetVerboseOutput(verboseOutput);

    auto filename = itksys::SystemTools::GetFilenameWithoutLastExtension(GetInputLocation());
    auto parentDir = itksys::SystemTools::GetParentDirectory(GetInputLocation());


    auto pathWithoutExtension = parentDir + "/" + filename;
    std::string ibdPath = pathWithoutExtension + ".ibd";
    std::string ibdPathUpper = pathWithoutExtension + ".IBD";
    
    if(!itksys::SystemTools::FileExists(ibdPath)){
      if (itksys::SystemTools::FileExists(ibdPathUpper))
        ibdPath = ibdPathUpper;
      else
      {
        MITK_WARN << "No binary file (.ibd/.IBD) found for: " << pathWithoutExtension;
      }
    }

    // m2::ImzMLSpectrumImage::ImzMLImageSource source;
    object->SetImzMLDataPath(this->GetInputLocation());
    object->SetBinaryDataPath(ibdPath);
    // object->GetImzMLSpectrumImageSourceList().emplace_back(source);
    object->GetSpectrumType().Format = SpectrumFormat::None;
    object->GetSpectrumType().XAxisLabel = "m/z";
    object->GetSpectrumType().YAxisLabel = "Intensity";

    {
      m2::ImzMLParser::ReadImageMetaData(object);
      m2::ImzMLParser::ReadImageSpectrumMetaData(object);
    }
    {
      object->InitializeGeometry();
    }
    {
      EvaluateSpectrumFormatType(object);
      LoadAssociatedData(object);
    }

    object->SetProperty("binary", mitk::BoolProperty::New(false));

    return {object.GetPointer()};
  }

  void ImzMLImageIO::EvaluateSpectrumFormatType(m2::SpectrumImage *object)
  {
    auto imzMLData = dynamic_cast<m2::ImzMLSpectrumImage *>(object);
    auto spectra = imzMLData->GetSpectra();

    bool hasTheSameMZAxisOffset = true;
    const auto mzAxisOffset = spectra[0].mzOffset;

    for (auto s : spectra)
    {
      if (s.mzOffset != mzAxisOffset)
      {
        hasTheSameMZAxisOffset = false;
      }
    }

    // check if the format type is set in the imzML fileContent element
    std::string formatType = object->GetPropertyValue<std::string>("m2aia.imzml.format_type");

    if (formatType.empty())
    {
      MITK_ERROR << "No format type found in the ImzML fileContent element. [IMS:1000030, IMS:1000031]";
      if (hasTheSameMZAxisOffset)
      {
        MITK_WARN << "All spectra have the same mz offset: " << hasTheSameMZAxisOffset;
      }
      formatType = "continuous";
      MITK_WARN << "Format type set to: '" << formatType << "'";

      object->SetPropertyValue<std::string>("m2aia.imzml.format_type", formatType);
    }

    // check if the spectrum type is set in the imzML fileContent element
    std::string spectrumType = object->GetPropertyValue<std::string>("m2aia.imzml.spectrum_type");

    if (spectrumType.empty())
    {
      MITK_ERROR << "No spectrum type found in the ImzML fileContent element. [MS:1000127, MS:1000128]";
      MITK_WARN << "Could not load the dataset due to invalid imzML file! Make sure to properly set the format type "
                   "and spectrum type in the imzML fileContent element.";
      MITK_WARN << "Fallback to centroid spectrum (MS:1000128)";
    }

    // MITK_WARN << "formatType: " << formatTypeProp << formatType;
    // MITK_WARN << "spectrumType: " << spectrumTypeProp << spectrumType;
    bool isProcessedSpectrum = formatType == "processed";
    bool isContinuousSpectrum = formatType == "continuous";
    bool isProfileSpectrum = spectrumType == "profile spectrum";
    bool isCentroidSpectrum = spectrumType == "centroid spectrum";

    if (!isProcessedSpectrum && !isContinuousSpectrum)
    {
      MITK_ERROR << "Set the continuos IMS:1000030) or processed (IMS:1000031) property in the ImzML "
                    "fileContent element.";
      MITK_ERROR << "Fallback to continuos (IMS:1000030)";

      object->GetSpectrumType().Format = m2::SpectrumFormat::ContinuousProfile;
    }

    if (!isCentroidSpectrum && !isProfileSpectrum)
    {
      MITK_ERROR << "Set the profile spectrum (MS:1000127) or centroid spectrum (MS:1000128) property in the ImzML "
                    "fileContent element.";
      if (isProcessedSpectrum)
      {
        MITK_ERROR << "Fallback to processed (IMS:1000031) centroid spectrum (MS:1000127)";
        object->GetSpectrumType().Format = m2::SpectrumFormat::ProcessedCentroid;
        object->SetPropertyValue("[MS:1000127] centroid spectrum", std::string());
        object->SetPropertyValue("m2aia.imzml.spectrum_type", "centroid spectrum"s);
      }

      if (isContinuousSpectrum)
      {
        MITK_ERROR << "Fallback to continuos (IMS:1000030) profile spectrum (MS:1000128)";
        object->GetSpectrumType().Format = m2::SpectrumFormat::ContinuousProfile;
        object->SetPropertyValue("[MS:1000128] profile spectrum", std::string());
        object->SetPropertyValue("m2aia.imzml.spectrum_type", "profile spectrum"s);
      }
    }

    if (object->GetProperty("[MS:1000128] profile spectrum") && object->GetProperty("[IMS:1000031] processed"))
    {
      MITK_WARN << "Processed profile spectrum is not fully supported! Check the ImzML file.";
    }

    if (isContinuousSpectrum && isProfileSpectrum)
      object->GetSpectrumType().Format = m2::SpectrumFormat::ContinuousProfile;
    else if (isProcessedSpectrum && isProfileSpectrum)
      object->GetSpectrumType().Format = m2::SpectrumFormat::ProcessedProfile;
    else if (isContinuousSpectrum && isCentroidSpectrum)
      object->GetSpectrumType().Format = m2::SpectrumFormat::ContinuousCentroid;
    else if (isProcessedSpectrum && isCentroidSpectrum)
      object->GetSpectrumType().Format = m2::SpectrumFormat::ProcessedCentroid;
  }

  void ImzMLImageIO::LoadAssociatedData(m2::ImzMLSpectrumImage *object)
  {
    const auto paths = BuildAssociatedPaths(GetInputLocation());
    const auto resolveAssociatedPath = [&](const std::string &suffix) {
      return PreferSidecarThenLegacy(paths.sidecarBase + suffix, paths.legacyBase + suffix);
    };

    auto maskPath = resolveAssociatedPath(".mask.nrrd");
    if (itksys::SystemTools::FileExists(maskPath))
    {
      auto maskData = mitk::IOUtil::Load(maskPath).at(0);
      
      // Try to cast to MultiLabelSegmentation first
      if (auto lsImage = dynamic_cast<mitk::MultiLabelSegmentation *>(maskData.GetPointer()))
      {
        auto groupImage = lsImage->GetGroupImage(0);
        if (ValidateChildImage(object, groupImage))
        {
          // Store the MultiLabelSegmentation directly
          object->SetMultilabelSegmentation(lsImage);
        }
      }
      // Otherwise, convert regular Image to MultiLabelSegmentation
      else if (auto maskImage = dynamic_cast<mitk::Image *>(maskData.GetPointer()))
      {
        if (ValidateChildImage(object, maskImage))
        {
          auto newLsImage = mitk::MultiLabelSegmentation::New();
          newLsImage->InitializeByLabeledImage(maskImage);
          // Store the MultiLabelSegmentation
          object->SetMultilabelSegmentation(newLsImage);
        }
      }
    }

    auto shiftImagePath = resolveAssociatedPath(".shift.nrrd");
    if (itksys::SystemTools::FileExists(shiftImagePath))
    {
      auto data = mitk::IOUtil::Load(shiftImagePath).at(0);
      object->SetShiftImage(dynamic_cast<mitk::Image *>(data.GetPointer()));
      data->GetGeometry()->SetOrigin(object->GetGeometry()->GetOrigin());
      data->GetGeometry()->SetSpacing(object->GetGeometry()->GetSpacing());
      data->GetGeometry()->SetIndexToWorldTransformByVtkMatrixWithoutChangingSpacing(object->GetGeometry()->GetVtkMatrix());
    }

    // for (auto type : m2::NormalizationStrategyTypeList)
    // {
    //   if (type == m2::NormalizationStrategyType::None)
    //     continue;

    //   auto normalizationImage = object->GetNormalizationImage(type);
    //   if (normalizationImage.IsNull())
    //     continue;

    //   const auto numPixels = std::accumulate(
    //     object->GetDimensions(),
    //     object->GetDimensions() + object->GetDimension(),
    //     1u,
    //     std::multiplies<unsigned int>());
    //   const auto numPixelsLoaded = std::accumulate(
    //     normalizationImage->GetDimensions(),
    //     normalizationImage->GetDimensions() + normalizationImage->GetDimension(),
    //     1u,
    //     std::multiplies<unsigned int>());

    //   const auto expectedComponentType = mitk::MakeScalarPixelType<m2::NormImagePixelType>().GetComponentType();
    //   const auto loadedComponentType = normalizationImage->GetPixelType().GetComponentType();

    //   if (numPixels != numPixelsLoaded || normalizationImage->GetDimension() != 3 || loadedComponentType != expectedComponentType)
    //   {
    //     MITK_WARN << "Normalization image does not match the expected float 3D layout for type "
    //               << m2::to_string(type) << ". Using lazy regeneration instead.";
    //     object->SetNormalizationImage(nullptr, type);
    //   }
    // }

    // auto normPath = pathWithoutExtension + ".norm.nrrd";
    // if (itksys::SystemTools::FileExists(normPath))
    // {
    //   auto data = mitk::IOUtil::Load(normPath).at(0);

    //   if (mitk::Equal(*object->GetGeometry(), *data->GetGeometry()))
    //   {
    //     auto type = m2::NormalizationStrategyType::External;
    //     object->SetNormalizationImage(dynamic_cast<mitk::Image *>(data.GetPointer()), type);
    //     object->SetNormalizationImageStatus(type, true);
    //   }
    //   else
    //   {
    //     MITK_ERROR << "External normalization image geometry is not equal to the loaded data";
    //   }
    // }

    auto pointsPath = resolveAssociatedPath(".mps");
    if (itksys::SystemTools::FileExists(pointsPath))
    {
      auto data = mitk::IOUtil::Load(pointsPath).at(0);
      object->SetPoints(dynamic_cast<mitk::PointSet *>(data.GetPointer()));
    }
  }

  ImzMLImageIO *ImzMLImageIO::IOClone() const
  {
    return new ImzMLImageIO(*this);
  }
} // namespace m2

#undef BOOST_TIMER_ENABLE_DEPRECATED