/*===================================================================

MSI applications for interactive analysis in MITK (M2aia)

Copyright (c) Jonas Cordes

All rights reserved.

This software is distributed WITHOUT ANY WARRANTY; without
even the implied warranty of MERCHANTABILITY or FITNESS FOR
A PARTICULAR PURPOSE.

See LICENSE.txt for details.

===================================================================*/

#include "mitkIOUtil.h"
#include <algorithm>
#include <signal/m2Normalization.h>
#include <m2ImzMLSpectrumImage.h>
#include <m2TestingConfig.h>
#include <m2TestFixture.h>
#include <mitkTestingMacros.h>
#include <numeric>
#include <random>
#include <itksys/SystemTools.hxx>
#include <mitkPointSet.h>

//#include <boost/algorithm/string.hpp>

class m2ImzMLImageIOTestSuite : public m2::TestFixture
{
  CPPUNIT_TEST_SUITE(m2ImzMLImageIOTestSuite);
  MITK_TEST(LoadTestData_shouldReturnTrue);
  MITK_TEST(InitializeImageAccess_shouldReturnTrue);
  MITK_TEST(Write_shouldCopySidecarsWithAlignedGeometry);
  MITK_TEST(Write_shouldWriteMovedPointSet);

  CPPUNIT_TEST_SUITE_END();

private:
  std::vector<double> ReadDoubleVector(const std::string &fileNameInM2aiaDir, char delim = '\n')
  {
    std::vector<double> signal;
    std::ifstream f(GetTestDataFilePath(fileNameInM2aiaDir, M2AIA_DATA_DIR));
    std::string line;
    while (std::getline(f, line, delim))
    {
      signal.push_back(std::stod(line));
    }
    return signal;
  }

  template <class T>
  void WriteVector(
    const std::vector<T> &vec,
    const std::string &fileNameInM2aiaDir,
    char delim = '\n')
  {
    std::ofstream f(GetTestDataFilePath(fileNameInM2aiaDir, M2AIA_DATA_DIR));

    for (unsigned int i = 0; i < vec.size(); i++)
    {
      f << std::setprecision(128) << vec[i];
      if (i < vec.size() - 1)
        f << delim;
    }
  }

public:
  void LoadTestData_shouldReturnTrue()
  {
    auto v = mitk::IOUtil::Load(GetTestDataFilePath("lipid.imzML", M2AIA_DATA_DIR));
    m2::ImzMLSpectrumImage::Pointer imzMLImage = dynamic_cast<m2::ImzMLSpectrumImage *>(v.back().GetPointer());
    CPPUNIT_ASSERT_ASSERTION_PASS(CPPUNIT_ASSERT(imzMLImage != nullptr));
  }

  void InitializeImageAccess_shouldReturnTrue()
  {
    auto v = mitk::IOUtil::Load(GetTestDataFilePath("lipid.imzML", M2AIA_DATA_DIR));
    m2::ImzMLSpectrumImage::Pointer imzMLImage = dynamic_cast<m2::ImzMLSpectrumImage *>(v.back().GetPointer());
    imzMLImage->SetNormalizationStrategy(m2::NormalizationStrategyType::None);
    imzMLImage->SetBaselineCorrectionStrategy(m2::BaselineCorrectionType::None);
    imzMLImage->SetSmoothingStrategy(m2::SmoothingType::None);
    imzMLImage->InitializeImageAccess();
    CPPUNIT_ASSERT_ASSERTION_PASS(CPPUNIT_ASSERT(imzMLImage != nullptr));

    std::vector<float> ints, mzs;
    imzMLImage->GetSpectrumFloat(0, mzs, ints);
    WriteVector(ints, "lipid_spectrum0.data");
    auto reference = ReadDoubleVector("lipid_spectrum0.data");

    using namespace std;
    CPPUNIT_ASSERT_EQUAL(true, equal(begin(ints), end(ints), begin(reference)));

  }

  static void AssertSameGeometry(const mitk::BaseGeometry *expected, const mitk::BaseGeometry *actual)
  {
    const auto *a = expected->GetVtkMatrix();
    const auto *b = actual->GetVtkMatrix();
    for (unsigned int r = 0; r < 3; ++r)
      for (unsigned int c = 0; c < 4; ++c) // includes origin column
        CPPUNIT_ASSERT_DOUBLES_EQUAL(a->GetElement(r, c), b->GetElement(r, c), 1e-9);
  }

  void Write_shouldCopySidecarsWithAlignedGeometry()
  {
    const std::string tmp = mitk::IOUtil::CreateTemporaryDirectory("m2ImzMLWrite_XXXXXX");
    const std::string srcDir = tmp + "/src", dstDir = tmp + "/dst";
    itksys::SystemTools::MakeDirectory(srcDir + "/lipid");
    itksys::SystemTools::MakeDirectory(dstDir);
    itksys::SystemTools::CopyFileAlways(GetTestDataFilePath("lipid.imzML", M2AIA_DATA_DIR), srcDir + "/lipid.imzML");
    itksys::SystemTools::CopyFileAlways(GetTestDataFilePath("lipid.ibd", M2AIA_DATA_DIR), srcDir + "/lipid.ibd");

    // Create sidecars with the original geometry: legacy layout and sidecar-directory layout
    {
      auto v = mitk::IOUtil::Load(srcDir + "/lipid.imzML");
      auto image = dynamic_cast<m2::ImzMLSpectrumImage *>(v.back().GetPointer());
      auto sidecar = mitk::Image::New();
      sidecar->Initialize(mitk::MakeScalarPixelType<float>(), *image->GetGeometry());
      mitk::IOUtil::Save(sidecar, srcDir + "/lipid.TIC.nrrd");
      mitk::IOUtil::Save(sidecar, srcDir + "/lipid-labels.nrrd");
      mitk::IOUtil::Save(sidecar, srcDir + "/lipid/lipid.RMS.nrrd");
    }

    auto v = mitk::IOUtil::Load(srcDir + "/lipid.imzML");
    m2::ImzMLSpectrumImage::Pointer image = dynamic_cast<m2::ImzMLSpectrumImage *>(v.back().GetPointer());

    // Rotate by 90 degree and translate (as done by a registration)
    {
      const auto spacing = image->GetGeometry()->GetSpacing();
      auto transform = mitk::AffineTransform3D::New();
      auto m = transform->GetMatrix();
      m.Fill(0);
      m[0][1] = -spacing[1];
      m[1][0] = spacing[0];
      m[2][2] = spacing[2];
      transform->SetMatrix(m);
      mitk::Vector3D offset;
      offset[0] = 0.835;
      offset[1] = -0.025;
      offset[2] = 0;
      transform->SetOffset(offset);
      image->GetGeometry()->SetIndexToWorldTransform(transform);
    }

    mitk::IOUtil::Save(image, dstDir + "/lipid_out.imzML");

    for (const std::string sidecar : {"/lipid_out.TIC.nrrd", "/lipid_out-labels.nrrd", "/lipid_out/lipid_out.RMS.nrrd"})
    {
      CPPUNIT_ASSERT_MESSAGE(sidecar, itksys::SystemTools::FileExists(dstDir + sidecar));
      auto loaded = mitk::IOUtil::Load(dstDir + sidecar);
      AssertSameGeometry(image->GetGeometry(), loaded.at(0)->GetGeometry());
    }

    // Reloading the written imzML reproduces the geometry (direction without spacing, fractional offsets)
    auto reloaded = mitk::IOUtil::Load(dstDir + "/lipid_out.imzML");
    AssertSameGeometry(image->GetGeometry(), reloaded.back()->GetGeometry());

    itksys::SystemTools::RemoveADirectory(tmp);
  }

  void Write_shouldWriteMovedPointSet()
  {
    const std::string tmp = mitk::IOUtil::CreateTemporaryDirectory("m2ImzMLWritePoints_XXXXXX");
    const std::string srcDir = tmp + "/src", dstDir = tmp + "/dst";
    itksys::SystemTools::MakeDirectory(srcDir + "/lipid");
    itksys::SystemTools::MakeDirectory(dstDir);
    itksys::SystemTools::CopyFileAlways(GetTestDataFilePath("lipid.imzML", M2AIA_DATA_DIR), srcDir + "/lipid.imzML");
    itksys::SystemTools::CopyFileAlways(GetTestDataFilePath("lipid.ibd", M2AIA_DATA_DIR), srcDir + "/lipid.ibd");

    mitk::Point3D p;
    p[0] = 0.1;
    p[1] = 0.2;
    p[2] = 0.0;
    {
      auto points = mitk::PointSet::New();
      points->InsertPoint(0, p);
      mitk::IOUtil::Save(points, srcDir + "/lipid/lipid.mps");
    }

    auto v = mitk::IOUtil::Load(srcDir + "/lipid.imzML");
    m2::ImzMLSpectrumImage::Pointer image = dynamic_cast<m2::ImzMLSpectrumImage *>(v.back().GetPointer());
    CPPUNIT_ASSERT(image->GetPoints().IsNotNull());

    // Move the image and its point set together, as the Data Tools and Position views do
    mitk::Vector3D delta;
    delta[0] = 1.5;
    delta[1] = -0.75;
    delta[2] = 0.0;
    image->GetGeometry()->Translate(delta);
    image->GetPoints()->GetGeometry()->Translate(delta);

    mitk::IOUtil::Save(image, dstDir + "/lipid_out.imzML");

    const std::string written = dstDir + "/lipid_out/lipid_out.mps";
    CPPUNIT_ASSERT(itksys::SystemTools::FileExists(written));
    const auto loaded = mitk::IOUtil::Load(written);
    auto reloaded = dynamic_cast<mitk::PointSet *>(loaded.at(0).GetPointer());
    CPPUNIT_ASSERT(reloaded != nullptr);
    CPPUNIT_ASSERT_EQUAL(1, reloaded->GetSize());
    const auto q = reloaded->GetPoint(0);
    for (unsigned int i = 0; i < 3; ++i)
      CPPUNIT_ASSERT_DOUBLES_EQUAL(p[i] + delta[i], q[i], 1e-9);

    itksys::SystemTools::RemoveADirectory(tmp);
  }
};

MITK_TEST_SUITE_REGISTRATION(m2ImzMLImageIO)
