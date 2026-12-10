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
#include <m2MultiComponentImageVtkMapper2D.h>
#include <m2TestFixture.h>
#include <mitkColorProperty.h>
#include <mitkImage.h>
#include <mitkImageWriteAccessor.h>
#include <mitkLevelWindowProperty.h>
#include <mitkRenderingTestHelper.h>
#include <mitkTestingMacros.h>
#include <vtkRenderWindow.h>

#include <array>
#include <cstdlib>
#include <cstring>
#include <memory>

namespace mc = m2::multicomponent;

/**
 * Renders an 8x8 image with three float components: the left half has component 0 = 1, the right half
 * component 2 = 1, everything else is 0. The colors in the middle of both halves are read back.
 */
class m2MultiComponentImageRenderingTestSuite : public m2::TestFixture
{
  CPPUNIT_TEST_SUITE(m2MultiComponentImageRenderingTestSuite);
  MITK_TEST(SingleModeShowsComponentZeroInGray);
  MITK_TEST(RGBModeMapsComponentsToRedGreenBlue);
  MITK_TEST(CompositeModeUsesChannelColors);
  MITK_TEST(SharedLevelWindowChangesContrastOfAllChannels);
  CPPUNIT_TEST_SUITE_END();

  static constexpr int kSize = 160;
  std::unique_ptr<mitk::RenderingTestHelper> m_Helper;
  mitk::DataNode::Pointer m_Node;

  using RGB = std::array<int, 3>;

  RGB PixelAt(int x, int y)
  {
    m_Helper->Render();
    unsigned char *data = m_Helper->GetVtkRenderWindow()->GetPixelData(x, y, x, y, 1);
    RGB rgb = {data[0], data[1], data[2]};
    delete[] data;
    return rgb;
  }

  RGB Left() { return PixelAt(kSize / 4, kSize / 2); }
  RGB Right() { return PixelAt(3 * kSize / 4, kSize / 2); }

  static void AssertColor(const RGB &expected, const RGB &actual)
  {
    for (int c = 0; c < 3; ++c)
      CPPUNIT_ASSERT_DOUBLES_EQUAL_MESSAGE("channel " + std::to_string(c) + ": expected " +
                                             std::to_string(expected[c]) + ", got " + std::to_string(actual[c]),
                                           expected[c],
                                           actual[c],
                                           2);
  }

public:
  void setUp() override
  {
    const unsigned int dimensions[] = {8, 8, 1};
    auto image = mitk::Image::New();
    image->Initialize(mitk::MakePixelType<itk::VectorImage<float, 3>>(3), 3, dimensions);
    {
      mitk::ImageWriteAccessor accessor(image);
      auto *data = static_cast<float *>(accessor.GetData());
      std::memset(data, 0, 8 * 8 * 3 * sizeof(float));
      for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x)
          data[(y * 8 + x) * 3 + (x < 4 ? 0 : 2)] = 1.f;
    }

    m_Node = mitk::DataNode::New();
    m_Node->SetData(image);
    m_Node->SetName("multi component");

    m_Helper = std::make_unique<mitk::RenderingTestHelper>(kSize, kSize);
    m_Helper->AddNodeToStorage(m_Node);
  }

  void tearDown() override
  {
    m_Helper.reset();
    m_Node = nullptr;
  }

  void SingleModeShowsComponentZeroInGray()
  {
    const RGB left = Left();
    const RGB right = Right();
    CPPUNIT_ASSERT(left[0] == left[1] && left[1] == left[2]);
    CPPUNIT_ASSERT(left[0] > right[0]);
  }

  void RGBModeMapsComponentsToRedGreenBlue()
  {
    m_Node->SetProperty(mc::ModePropertyName, m2::MultiComponentModeProperty::New("rgb"));
    AssertColor({255, 0, 0}, Left());
    AssertColor({0, 0, 255}, Right());

    // the range was estimated and stored for the level window widget
    mitk::LevelWindow levelWindow;
    CPPUNIT_ASSERT(m_Node->GetLevelWindow(levelWindow, nullptr, mc::SharedLevelWindowPropertyName));
    CPPUNIT_ASSERT_DOUBLES_EQUAL(1.0, levelWindow.GetUpperWindowBound(), 1e-6);
  }

  void CompositeModeUsesChannelColors()
  {
    m_Node->SetProperty(mc::ModePropertyName, m2::MultiComponentModeProperty::New("composite"));
    m_Node->SetStringProperty(mc::ChannelsPropertyName, "2,0");
    AssertColor({0, 255, 0}, Left()); // component 0 is the second listed channel: green by default
    AssertColor({255, 0, 0}, Right());

    mitk::Color yellow;
    yellow.Set(1.f, 1.f, 0.f);
    m_Node->SetProperty(mc::ChannelPropertyName(2, mc::ChannelColorName), mitk::ColorProperty::New(yellow));
    AssertColor({255, 255, 0}, Right());

    m_Node->SetBoolProperty(mc::ChannelPropertyName(0, mc::ChannelVisibleName).c_str(), false);
    AssertColor({0, 0, 0}, Left());
  }

  void SharedLevelWindowChangesContrastOfAllChannels()
  {
    m_Node->SetProperty(mc::ModePropertyName, m2::MultiComponentModeProperty::New("rgb"));
    Left(); // estimate the range

    auto *property = dynamic_cast<mitk::LevelWindowProperty *>(m_Node->GetProperty(mc::SharedLevelWindowPropertyName));
    CPPUNIT_ASSERT(property != nullptr);
    auto levelWindow = property->GetLevelWindow();
    levelWindow.SetWindowBounds(0.0, 2.0);
    property->SetLevelWindow(levelWindow);

    AssertColor({128, 0, 0}, Left());
    AssertColor({0, 0, 128}, Right());
  }
};

MITK_TEST_SUITE_REGISTRATION(m2MultiComponentImageRendering)
