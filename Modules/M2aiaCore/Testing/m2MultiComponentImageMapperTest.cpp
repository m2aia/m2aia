/*===================================================================

MSI applications for interactive analysis in MITK (M2aia)

Copyright (c) Jonas Cordes

All rights reserved.

This software is distributed WITHOUT ANY WARRANTY; without
even the implied warranty of MERCHANTABILITY or FITNESS FOR
A PARTICULAR PURPOSE.

See LICENSE.txt for details.

===================================================================*/

#include <cppunit/TestAssert.h>
#include <itkVectorImage.h>
#include <m2MultiComponentCompositeFilter.h>
#include <m2MultiComponentImageVtkMapper2D.h>
#include <m2TestFixture.h>
#include <mitkImage.h>
#include <mitkIOUtil.h>
#include <mitkImageWriteAccessor.h>
#include <mitkSceneIO.h>
#include <mitkStandaloneDataStorage.h>
#include <mitkTestingMacros.h>
#include <vtkImageData.h>
#include <vtkSmartPointer.h>

#include <cstring>
#include <filesystem>
#include <vector>

namespace
{
  /** Vector image of the given size; the values are given pixel by pixel, component by component. */
  template <class T>
  mitk::Image::Pointer MakeVectorImage(unsigned int width,
                                       unsigned int height,
                                       unsigned int components,
                                       const std::vector<T> &values)
  {
    const unsigned int dimensions[] = {width, height, 1};
    auto image = mitk::Image::New();
    image->Initialize(mitk::MakePixelType<itk::VectorImage<T, 3>>(components), 3, dimensions);
    mitk::ImageWriteAccessor accessor(image);
    std::memcpy(accessor.GetData(), values.data(), values.size() * sizeof(T));
    return image;
  }
} // namespace

class m2MultiComponentImageMapperTestSuite : public m2::TestFixture
{
  CPPUNIT_TEST_SUITE(m2MultiComponentImageMapperTestSuite);
  MITK_TEST(ParseChannelsSkipsInvalidAndRepeatedEntries);
  MITK_TEST(PercentileRangeIgnoresOutliers);
  MITK_TEST(SharedRangePoolsAllChannels);
  MITK_TEST(AutoRangeOfUnsignedCharIsNative);
  MITK_TEST(NaNValuesAreIgnored);
  MITK_TEST(CompositeMapsRangesAndColors);
  MITK_TEST(CompositeMaximumAndGamma);
  MITK_TEST(FactoryCreatesMapperAndDefaultsForVectorImages);
  MITK_TEST(EnumerationPropertiesSurviveSceneRoundTrip);
  CPPUNIT_TEST_SUITE_END();

  using Mapper = m2::MultiComponentImageVtkMapper2D;
  using Strategy = m2::MultiComponentRangeStrategyProperty;

public:
  void ParseChannelsSkipsInvalidAndRepeatedEntries()
  {
    const auto channels = Mapper::ParseChannels(" 2, 0,x,2,9,-1,1a, 1 ", 3);
    CPPUNIT_ASSERT_EQUAL(size_t(3), channels.size());
    CPPUNIT_ASSERT_EQUAL(2u, channels[0]);
    CPPUNIT_ASSERT_EQUAL(0u, channels[1]);
    CPPUNIT_ASSERT_EQUAL(1u, channels[2]);
    CPPUNIT_ASSERT(Mapper::ParseChannels("", 3).empty());
  }

  void PercentileRangeIgnoresOutliers()
  {
    // component 0: 0..999 plus one outlier, component 1: constant
    std::vector<float> values;
    for (int i = 0; i < 1000; ++i)
      values.insert(values.end(), {static_cast<float>(i), 5.f});
    values.insert(values.end(), {1e6f, 5.f});
    auto image = MakeVectorImage<float>(1001, 1, 2, values);

    const auto ranges = Mapper::EstimateRanges(image, 0, {0, 1}, Strategy::Percentile, 1.0, 99.0, false);
    CPPUNIT_ASSERT_EQUAL(size_t(2), ranges.size());
    CPPUNIT_ASSERT_DOUBLES_EQUAL(10.0, ranges[0].lower, 1.0);
    CPPUNIT_ASSERT_DOUBLES_EQUAL(990.0, ranges[0].upper, 1.0);
    CPPUNIT_ASSERT_DOUBLES_EQUAL(1e6, ranges[0].max, 1e-6);
    CPPUNIT_ASSERT_DOUBLES_EQUAL(5.0, ranges[1].lower, 1e-6);

    const auto minMax = Mapper::EstimateRanges(image, 0, {0}, Strategy::MinMax, 1.0, 99.0, false);
    CPPUNIT_ASSERT_DOUBLES_EQUAL(0.0, minMax[0].lower, 1e-6);
    CPPUNIT_ASSERT_DOUBLES_EQUAL(1e6, minMax[0].upper, 1e-6);
  }

  void SharedRangePoolsAllChannels()
  {
    auto image = MakeVectorImage<double>(2, 1, 2, {0.0, 10.0, 1.0, 20.0});
    const auto ranges = Mapper::EstimateRanges(image, 0, {0, 1}, Strategy::MinMax, 0, 100, true);
    CPPUNIT_ASSERT_EQUAL(size_t(1), ranges.size());
    CPPUNIT_ASSERT_DOUBLES_EQUAL(0.0, ranges[0].lower, 1e-9);
    CPPUNIT_ASSERT_DOUBLES_EQUAL(20.0, ranges[0].upper, 1e-9);
  }

  void AutoRangeOfUnsignedCharIsNative()
  {
    auto image = MakeVectorImage<unsigned char>(2, 1, 3, {10, 20, 30, 40, 50, 60});
    const auto ranges = Mapper::EstimateRanges(image, 0, {0, 1, 2}, Strategy::Auto, 0.5, 99.5, true);
    CPPUNIT_ASSERT_DOUBLES_EQUAL(0.0, ranges[0].lower, 1e-9);
    CPPUNIT_ASSERT_DOUBLES_EQUAL(255.0, ranges[0].upper, 1e-9);
    CPPUNIT_ASSERT_DOUBLES_EQUAL(10.0, ranges[0].min, 1e-9);
    CPPUNIT_ASSERT_DOUBLES_EQUAL(60.0, ranges[0].max, 1e-9);
  }

  void NaNValuesAreIgnored()
  {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    auto image = MakeVectorImage<float>(3, 1, 2, {nan, 0.f, 2.f, 0.f, 4.f, 0.f});
    const auto ranges = Mapper::EstimateRanges(image, 0, {0}, Strategy::MinMax, 0, 100, false);
    CPPUNIT_ASSERT_DOUBLES_EQUAL(2.0, ranges[0].lower, 1e-9);
    CPPUNIT_ASSERT_DOUBLES_EQUAL(4.0, ranges[0].upper, 1e-9);
  }

  static vtkSmartPointer<vtkImageData> MakeSlice(const std::vector<float> &values, int components)
  {
    auto slice = vtkSmartPointer<vtkImageData>::New();
    slice->SetDimensions(static_cast<int>(values.size()) / components, 1, 1);
    slice->AllocateScalars(VTK_FLOAT, components);
    std::memcpy(slice->GetScalarPointer(), values.data(), values.size() * sizeof(float));
    return slice;
  }

  static std::vector<int> RunComposite(vtkM2aiaMultiComponentCompositeFilter *filter, vtkImageData *slice)
  {
    filter->SetInputData(slice);
    filter->Update();
    auto *output = filter->GetOutput();
    CPPUNIT_ASSERT_EQUAL(3, output->GetNumberOfScalarComponents());
    CPPUNIT_ASSERT_EQUAL(VTK_UNSIGNED_CHAR, output->GetScalarType());
    const auto *data = static_cast<const unsigned char *>(output->GetScalarPointer());
    return std::vector<int>(data, data + 3 * output->GetNumberOfPoints());
  }

  void CompositeMapsRangesAndColors()
  {
    // two pixels, three components
    auto slice = MakeSlice({0.f, 5.f, 10.f, /**/ 10.f, 20.f, 0.f}, 3);
    auto filter = vtkSmartPointer<vtkM2aiaMultiComponentCompositeFilter>::New();
    filter->SetChannels({{0, 0.0, 10.0, {1, 0, 0}}, {2, 0.0, 10.0, {0, 0, 1}}, {1, 0.0, 10.0, {0, 1, 0}}});
    const auto rgb = RunComposite(filter, slice);
    CPPUNIT_ASSERT_EQUAL(0, rgb[0]);
    CPPUNIT_ASSERT_EQUAL(128, rgb[1]); // 5 of [0, 10]
    CPPUNIT_ASSERT_EQUAL(255, rgb[2]);
    CPPUNIT_ASSERT_EQUAL(255, rgb[3]);
    CPPUNIT_ASSERT_EQUAL(255, rgb[4]); // 20 is clamped
    CPPUNIT_ASSERT_EQUAL(0, rgb[5]);

    // additive blend of two channels with the same color saturates at white
    filter->SetChannels({{0, 0.0, 10.0, {1, 1, 1}}, {1, 0.0, 10.0, {1, 1, 1}}});
    const auto sum = RunComposite(filter, slice);
    CPPUNIT_ASSERT_EQUAL(128, sum[0]);
    CPPUNIT_ASSERT_EQUAL(255, sum[3]);
  }

  void CompositeMaximumAndGamma()
  {
    auto slice = MakeSlice({2.5f, 5.f}, 2);
    auto filter = vtkSmartPointer<vtkM2aiaMultiComponentCompositeFilter>::New();
    filter->SetChannels({{0, 0.0, 10.0, {1, 1, 1}}, {1, 0.0, 10.0, {1, 1, 1}}});
    filter->SetBlendMode(vtkM2aiaMultiComponentCompositeFilter::Maximum);
    CPPUNIT_ASSERT_EQUAL(128, RunComposite(filter, slice)[0]);

    filter->SetGamma(2.0);
    CPPUNIT_ASSERT_EQUAL(64, RunComposite(filter, slice)[0]); // 0.5^2
  }

  void FactoryCreatesMapperAndDefaultsForVectorImages()
  {
    auto vectorNode = mitk::DataNode::New();
    vectorNode->SetData(MakeVectorImage<float>(2, 1, 5, std::vector<float>(10, 0.f)));
    CPPUNIT_ASSERT(dynamic_cast<Mapper *>(vectorNode->GetMapper(mitk::BaseRenderer::Standard2D)) != nullptr);

    std::string channels;
    CPPUNIT_ASSERT(vectorNode->GetStringProperty(m2::multicomponent::ChannelsPropertyName, channels));
    CPPUNIT_ASSERT_EQUAL(std::string("0,1,2"), channels);
    auto *mode = dynamic_cast<m2::MultiComponentModeProperty *>(
      vectorNode->GetProperty(m2::multicomponent::ModePropertyName));
    CPPUNIT_ASSERT(mode != nullptr);
    CPPUNIT_ASSERT_EQUAL(std::string("single"), mode->GetValueAsString());

    const unsigned int dimensions[] = {2, 1, 1};
    auto scalarImage = mitk::Image::New();
    scalarImage->Initialize(mitk::MakeScalarPixelType<float>(), 3, dimensions);
    auto scalarNode = mitk::DataNode::New();
    scalarNode->SetData(scalarImage);
    CPPUNIT_ASSERT(dynamic_cast<Mapper *>(scalarNode->GetMapper(mitk::BaseRenderer::Standard2D)) == nullptr);
    CPPUNIT_ASSERT(scalarNode->GetProperty(m2::multicomponent::ModePropertyName) == nullptr);
  }
  void EnumerationPropertiesSurviveSceneRoundTrip()
  {
    auto node = mitk::DataNode::New();
    node->SetName("vector");
    node->SetData(MakeVectorImage<float>(2, 1, 3, std::vector<float>(6, 1.f)));
    node->SetProperty(m2::multicomponent::ModePropertyName, m2::MultiComponentModeProperty::New("composite"));
    node->SetProperty(m2::multicomponent::RangeStrategyPropertyName, m2::MultiComponentRangeStrategyProperty::New("minmax"));
    node->SetProperty(m2::multicomponent::BlendPropertyName, m2::MultiComponentBlendProperty::New("maximum"));

    auto storage = mitk::StandaloneDataStorage::New();
    storage->Add(node);
    const auto filename = mitk::IOUtil::CreateTemporaryFile("m2multicomponent_XXXXXX.mitk");
    auto sceneIO = mitk::SceneIO::New();
    CPPUNIT_ASSERT(sceneIO->SaveScene(storage->GetAll(), storage, filename));
    auto loaded = sceneIO->LoadScene(filename);
    std::filesystem::remove(filename);

    auto loadedNode = loaded->GetNamedNode("vector");
    CPPUNIT_ASSERT(loadedNode != nullptr);
    auto *mode = dynamic_cast<m2::MultiComponentModeProperty *>(loadedNode->GetProperty(m2::multicomponent::ModePropertyName));
    auto *strategy = dynamic_cast<m2::MultiComponentRangeStrategyProperty *>(
      loadedNode->GetProperty(m2::multicomponent::RangeStrategyPropertyName));
    auto *blend = dynamic_cast<m2::MultiComponentBlendProperty *>(loadedNode->GetProperty(m2::multicomponent::BlendPropertyName));
    CPPUNIT_ASSERT(mode != nullptr && strategy != nullptr && blend != nullptr);
    CPPUNIT_ASSERT_EQUAL(std::string("composite"), mode->GetValueAsString());
    CPPUNIT_ASSERT_EQUAL(std::string("minmax"), strategy->GetValueAsString());
    CPPUNIT_ASSERT_EQUAL(std::string("maximum"), blend->GetValueAsString());
  }
};

MITK_TEST_SUITE_REGISTRATION(m2MultiComponentImageMapper)
