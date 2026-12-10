/*===================================================================

MSI applications for interactive analysis in MITK (M2aia)

Copyright (c) Jonas Cordes.

All rights reserved.

This software is distributed WITHOUT ANY WARRANTY; without
even the implied warranty of MERCHANTABILITY or FITNESS FOR
A PARTICULAR PURPOSE.

See LICENSE.txt or https://www.github.com/jtfcordes/m2aia for details.

===================================================================*/

#include <m2MultiComponentImageVtkMapper2D.h>

#include <m2MultiComponentCompositeFilter.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <mitkColorProperty.h>
#include <mitkImageReadAccessor.h>
#include <mitkLevelWindowProperty.h>
#include <mitkProperties.h>
#include <mitkStringProperty.h>
#include <vtkMitkLevelWindowFilter.h>
#include <sstream>
#include <type_traits>
#include <vtkImageData.h>
#include <vtkLookupTable.h>

namespace
{
  namespace mc = m2::multicomponent;

  /** At most this many values per component are sampled to estimate a display range. */
  constexpr size_t kMaxSamplesPerComponent = size_t(1) << 20;

  template <class T>
  struct TypeTag
  {
    using type = T;
  };

  template <class F>
  bool DispatchComponentType(itk::IOComponentEnum type, F &&f)
  {
    switch (type)
    {
      case itk::IOComponentEnum::UCHAR: f(TypeTag<unsigned char>{}); return true;
      case itk::IOComponentEnum::CHAR: f(TypeTag<signed char>{}); return true;
      case itk::IOComponentEnum::USHORT: f(TypeTag<unsigned short>{}); return true;
      case itk::IOComponentEnum::SHORT: f(TypeTag<short>{}); return true;
      case itk::IOComponentEnum::UINT: f(TypeTag<unsigned int>{}); return true;
      case itk::IOComponentEnum::INT: f(TypeTag<int>{}); return true;
      case itk::IOComponentEnum::ULONG: f(TypeTag<unsigned long>{}); return true;
      case itk::IOComponentEnum::LONG: f(TypeTag<long>{}); return true;
      case itk::IOComponentEnum::ULONGLONG: f(TypeTag<unsigned long long>{}); return true;
      case itk::IOComponentEnum::LONGLONG: f(TypeTag<long long>{}); return true;
      case itk::IOComponentEnum::FLOAT: f(TypeTag<float>{}); return true;
      case itk::IOComponentEnum::DOUBLE: f(TypeTag<double>{}); return true;
      default: return false;
    }
  }

  /** Value of an enumeration property (any EnumerationProperty or a StringProperty, e.g. set from a script). */
  std::string GetEnumValue(const mitk::DataNode *node,
                           const std::string &name,
                           const mitk::BaseRenderer *renderer,
                           const std::string &fallback)
  {
    const auto *property = node->GetProperty(name.c_str(), renderer);
    if (const auto *enumeration = dynamic_cast<const mitk::EnumerationProperty *>(property))
      return enumeration->GetValueAsString();
    if (const auto *string = dynamic_cast<const mitk::StringProperty *>(property))
      return string->GetValue();
    return fallback;
  }

  template <class EnumProperty>
  auto GetEnumId(const mitk::DataNode *node, const std::string &name, const mitk::BaseRenderer *renderer)
  {
    auto reference = EnumProperty::New(); // default value, also used to translate names
    reference->SetValue(GetEnumValue(node, name, renderer, reference->GetValueAsString()));
    return reference;
  }

  double Percentile(std::vector<double> &values, double percent)
  {
    const auto index = static_cast<size_t>(std::clamp(percent, 0.0, 100.0) / 100.0 * (values.size() - 1));
    std::nth_element(values.begin(), values.begin() + index, values.end());
    return values[index];
  }

  void StoreLevelWindow(mitk::DataNode *node, const std::string &name, const m2::MultiComponentImageVtkMapper2D::ValueRange &range, bool floating)
  {
    mitk::LevelWindow levelWindow;
    levelWindow.SetRangeMinMax(range.min, range.max > range.min ? range.max : range.min + 1);
    levelWindow.SetDefaultBoundaries(range.lower, range.upper);
    levelWindow.SetWindowBounds(range.lower, range.upper);
    levelWindow.SetFloatingValues(floating);

    // modify an existing property, so that observers (level window widget) stay connected
    if (auto *property = dynamic_cast<mitk::LevelWindowProperty *>(node->GetProperty(name.c_str())))
      property->SetLevelWindow(levelWindow);
    else
      node->SetProperty(name, mitk::LevelWindowProperty::New(levelWindow));
  }

  bool IsFloatingPoint(const mitk::Image *image)
  {
    const auto type = image->GetPixelType().GetComponentType();
    return type == itk::IOComponentEnum::FLOAT || type == itk::IOComponentEnum::DOUBLE;
  }
} // namespace

m2::MultiComponentImageVtkMapper2D::CompositeStorage::CompositeStorage()
  : m_Compositor(vtkSmartPointer<vtkM2aiaMultiComponentCompositeFilter>::New()),
    m_IdentityLookupTable(vtkSmartPointer<vtkLookupTable>::New())
{
  // The level window filter maps RGB input with the table range to [0, 255]; [0, 255] keeps the composite.
  m_IdentityLookupTable->SetTableRange(0.0, 255.0);
}

m2::MultiComponentImageVtkMapper2D::CompositeStorage::~CompositeStorage() = default;

bool m2::MultiComponentImageVtkMapper2D::IsMultiComponentImageNode(const mitk::DataNode *node)
{
  if (node == nullptr)
    return false;
  const auto *image = dynamic_cast<const mitk::Image *>(node->GetData());
  if (image == nullptr || !image->IsInitialized())
    return false;
  const std::string className = image->GetNameOfClass();
  if (className == "TensorImage" || className == "OdfImage" || className == "ShImage")
    return false;
  return image->GetPixelType().GetNumberOfComponents() > 1;
}

void m2::MultiComponentImageVtkMapper2D::SetDefaultProperties(mitk::DataNode *node,
                                                              mitk::BaseRenderer *renderer,
                                                              bool overwrite)
{
  if (!IsMultiComponentImageNode(node))
    return;

  const auto *image = static_cast<const mitk::Image *>(node->GetData());
  const unsigned int numberOfComponents = image->GetPixelType().GetNumberOfComponents();
  std::ostringstream channels;
  for (unsigned int c = 0; c < std::min(3u, numberOfComponents); ++c)
    channels << (c ? "," : "") << c;

  node->AddProperty(mc::ModePropertyName, MultiComponentModeProperty::New(), renderer, overwrite);
  node->AddProperty(mc::ChannelsPropertyName, mitk::StringProperty::New(channels.str()), renderer, overwrite);
  node->AddProperty(mc::BlendPropertyName, MultiComponentBlendProperty::New(), renderer, overwrite);
  node->AddProperty(mc::GammaPropertyName, mitk::FloatProperty::New(1.0f), renderer, overwrite);
  node->AddProperty(mc::RangeStrategyPropertyName, MultiComponentRangeStrategyProperty::New(), renderer, overwrite);
  node->AddProperty(mc::RangeLowerPercentilePropertyName, mitk::FloatProperty::New(0.5f), renderer, overwrite);
  node->AddProperty(mc::RangeUpperPercentilePropertyName, mitk::FloatProperty::New(99.5f), renderer, overwrite);
  node->AddProperty(mc::RangeSharedPropertyName, mitk::BoolProperty::New(true), renderer, overwrite);
}

std::vector<unsigned int> m2::MultiComponentImageVtkMapper2D::ParseChannels(const std::string &channels,
                                                                            unsigned int numberOfComponents)
{
  std::vector<unsigned int> result;
  std::istringstream stream(channels);
  std::string token;
  while (std::getline(stream, token, ','))
  {
    try
    {
      size_t parsed = 0;
      const long value = std::stol(token, &parsed);
      const bool trailingGarbage = token.find_first_not_of(" \t", parsed) != std::string::npos;
      if (trailingGarbage || value < 0 || value >= static_cast<long>(numberOfComponents))
        continue;
      if (std::find(result.begin(), result.end(), static_cast<unsigned int>(value)) == result.end())
        result.push_back(static_cast<unsigned int>(value));
    }
    catch (const std::exception &)
    {
      // not a number: skip the entry
    }
  }
  return result;
}

mitk::Color m2::MultiComponentImageVtkMapper2D::DefaultChannelColor(unsigned int position)
{
  static const float palette[][3] = {{1.f, 0.f, 0.f},   {0.f, 1.f, 0.f},   {0.f, 0.f, 1.f}, {0.f, 1.f, 1.f},
                                     {1.f, 0.f, 1.f},   {1.f, 1.f, 0.f},   {1.f, .5f, 0.f}, {.5f, 0.f, 1.f},
                                     {0.f, 1.f, .5f},   {1.f, 1.f, 1.f}};
  const auto &c = palette[position % (sizeof(palette) / sizeof(palette[0]))];
  mitk::Color color;
  color.Set(c[0], c[1], c[2]);
  return color;
}

std::vector<m2::MultiComponentImageVtkMapper2D::ValueRange> m2::MultiComponentImageVtkMapper2D::EstimateRanges(
  const mitk::Image *image,
  unsigned int timeStep,
  const std::vector<unsigned int> &components,
  MultiComponentRangeStrategyProperty::Strategy strategy,
  double lowerPercentile,
  double upperPercentile,
  bool shared)
{
  std::vector<std::vector<double>> samples(shared ? 1 : components.size());
  if (image == nullptr || !image->IsInitialized() || components.empty())
    return std::vector<ValueRange>(samples.size());

  const auto pixelType = image->GetPixelType();
  const unsigned int numberOfComponents = pixelType.GetNumberOfComponents();
  size_t numberOfPixels = 1;
  for (unsigned int d = 0; d < std::min(3u, image->GetDimension()); ++d)
    numberOfPixels *= image->GetDimension(d);
  const size_t stride = std::max<size_t>(1, numberOfPixels / kMaxSamplesPerComponent);

  bool integerType = false;
  double typeLowest = 0.0;
  double typeMax = 0.0;

  mitk::ImageReadAccessor accessor(image, image->GetVolumeData(timeStep));
  const bool known = DispatchComponentType(pixelType.GetComponentType(), [&](auto tag) {
    using T = typename decltype(tag)::type;
    if constexpr (std::is_integral_v<T>)
    {
      integerType = true;
      typeLowest = static_cast<double>(std::numeric_limits<T>::lowest());
      typeMax = static_cast<double>(std::numeric_limits<T>::max());
    }
    const T *data = static_cast<const T *>(accessor.GetData());
    for (auto &s : samples)
      s.reserve((numberOfPixels / stride + 1) * (shared ? components.size() : 1));
    for (size_t i = 0; i < numberOfPixels; i += stride)
    {
      const T *pixel = data + i * numberOfComponents;
      for (size_t k = 0; k < components.size(); ++k)
      {
        const double value = static_cast<double>(pixel[components[k]]);
        if (std::isfinite(value))
          samples[shared ? 0 : k].push_back(value);
      }
    }
  });
  if (!known)
    mitkThrow() << "Unsupported component type of multi component image";

  if (strategy == MultiComponentRangeStrategyProperty::Auto)
    strategy = pixelType.GetComponentType() == itk::IOComponentEnum::UCHAR ? MultiComponentRangeStrategyProperty::Native
                                                                            : MultiComponentRangeStrategyProperty::Percentile;
  if (strategy == MultiComponentRangeStrategyProperty::Native && !integerType)
    strategy = MultiComponentRangeStrategyProperty::MinMax;
  if (lowerPercentile > upperPercentile)
    std::swap(lowerPercentile, upperPercentile);

  std::vector<ValueRange> ranges;
  for (auto &values : samples)
  {
    ValueRange range;
    if (!values.empty())
    {
      const auto [minIt, maxIt] = std::minmax_element(values.begin(), values.end());
      range.min = *minIt;
      range.max = *maxIt;
      switch (strategy)
      {
        case MultiComponentRangeStrategyProperty::Native:
          range.lower = typeLowest;
          range.upper = typeMax;
          break;
        case MultiComponentRangeStrategyProperty::Percentile:
          range.lower = Percentile(values, lowerPercentile);
          range.upper = Percentile(values, upperPercentile);
          break;
        default:
          range.lower = range.min;
          range.upper = range.max;
      }
    }
    ranges.push_back(range);
  }
  return ranges;
}

void m2::MultiComponentImageVtkMapper2D::UpdateDisplayRanges(const std::vector<unsigned int> &channels,
                                                             bool shared,
                                                             mitk::BaseRenderer *renderer)
{
  auto *node = this->GetDataNode();
  const auto *image = this->GetInput();

  const auto strategy = GetEnumId<MultiComponentRangeStrategyProperty>(node, mc::RangeStrategyPropertyName, renderer);
  float lowerPercentile = 0.5f;
  float upperPercentile = 99.5f;
  node->GetFloatProperty(mc::RangeLowerPercentilePropertyName, lowerPercentile, renderer);
  node->GetFloatProperty(mc::RangeUpperPercentilePropertyName, upperPercentile, renderer);

  std::ostringstream key;
  for (size_t k = 0; k < channels.size(); ++k)
    key << (k ? "," : "") << channels[k];
  key << "|" << strategy->GetValueAsString() << "|" << lowerPercentile << "|" << upperPercentile << "|"
      << (shared ? "shared" : "per channel");
  std::string estimatedFor;
  node->GetStringProperty(mc::RangeEstimatedForPropertyName, estimatedFor);
  const bool settingsChanged = estimatedFor != key.str();

  // Without changed settings only channels that have no range yet are estimated, so edited ranges are kept.
  std::vector<unsigned int> missing;
  if (settingsChanged)
    missing = channels;
  else if (!shared)
    for (const auto c : channels)
      if (node->GetProperty(mc::ChannelPropertyName(c, mc::ChannelLevelWindowName).c_str()) == nullptr)
        missing.push_back(c);

  if (missing.empty())
    return;

  const auto ranges = EstimateRanges(
    image, this->GetTimestep(), missing, strategy->GetStrategy(), lowerPercentile, upperPercentile, shared);
  const bool floating = IsFloatingPoint(image);
  if (shared)
    StoreLevelWindow(node, mc::SharedLevelWindowPropertyName, ranges.front(), floating);
  else
    for (size_t k = 0; k < missing.size(); ++k)
      StoreLevelWindow(node, mc::ChannelPropertyName(missing[k], mc::ChannelLevelWindowName), ranges[k], floating);

  node->SetStringProperty(mc::RangeEstimatedForPropertyName, key.str().c_str());
}

void m2::MultiComponentImageVtkMapper2D::GenerateDataForRenderer(mitk::BaseRenderer *renderer)
{
  Superclass::GenerateDataForRenderer(renderer);

  auto *localStorage = this->GetLocalStorage(renderer);
  auto *node = this->GetDataNode();
  if (node == nullptr || localStorage->m_ReslicedImage == nullptr ||
      localStorage->m_PublicActors != localStorage->m_Actors.Get())
    return;

  bool binary = false;
  node->GetBoolProperty("binary", binary, renderer);
  const auto mode = GetEnumId<MultiComponentModeProperty>(node, mc::ModePropertyName, renderer)->GetMode();
  if (binary || mode == MultiComponentModeProperty::Single)
    return;

  const unsigned int numberOfComponents = localStorage->m_ReslicedImage->GetNumberOfScalarComponents();
  std::string channelList = "0,1,2";
  node->GetStringProperty(mc::ChannelsPropertyName, channelList, renderer);
  auto channels = ParseChannels(channelList, numberOfComponents);
  if (mode == MultiComponentModeProperty::RGB && channels.size() > 3)
    channels.resize(3);
  if (channels.empty())
    return; // nothing valid to composite: keep the rendering of the superclass

  bool shared = true;
  node->GetBoolProperty(mc::RangeSharedPropertyName, shared, renderer);
  this->UpdateDisplayRanges(channels, shared, renderer);

  mitk::LevelWindow sharedLevelWindow;
  node->GetLevelWindow(sharedLevelWindow, renderer, mc::SharedLevelWindowPropertyName);

  std::vector<vtkM2aiaMultiComponentCompositeFilter::Channel> compositeChannels;
  for (unsigned int position = 0; position < channels.size(); ++position)
  {
    const unsigned int component = channels[position];

    const auto visibleName = mc::ChannelPropertyName(component, mc::ChannelVisibleName);
    bool visible = true;
    if (!node->GetBoolProperty(visibleName.c_str(), visible, renderer))
      node->SetBoolProperty(visibleName.c_str(), true);
    if (!visible)
      continue;

    vtkM2aiaMultiComponentCompositeFilter::Channel channel;
    channel.component = static_cast<int>(component);

    mitk::Color color = DefaultChannelColor(position);
    if (mode == MultiComponentModeProperty::Composite)
    {
      const auto colorName = mc::ChannelPropertyName(component, mc::ChannelColorName);
      mitk::ColorProperty *colorProperty = nullptr;
      if (node->GetProperty(colorProperty, colorName.c_str(), renderer) && colorProperty != nullptr)
        color = colorProperty->GetColor();
      else
        node->SetProperty(colorName, mitk::ColorProperty::New(color));
    }
    channel.color = {color.GetRed(), color.GetGreen(), color.GetBlue()};

    mitk::LevelWindow levelWindow = sharedLevelWindow;
    if (!shared)
      node->GetLevelWindow(levelWindow, renderer, mc::ChannelPropertyName(component, mc::ChannelLevelWindowName).c_str());
    channel.lower = levelWindow.GetLowerWindowBound();
    channel.upper = levelWindow.GetUpperWindowBound();

    compositeChannels.push_back(channel);
  }

  float gamma = 1.0f;
  node->GetFloatProperty(mc::GammaPropertyName, gamma, renderer);
  const auto blend = GetEnumId<MultiComponentBlendProperty>(node, mc::BlendPropertyName, renderer)->GetBlend();

  auto *storage = m_CompositeLSH.GetLocalStorage(renderer);
  auto *compositor = storage->m_Compositor.Get();
  compositor->SetInputData(localStorage->m_ReslicedImage);
  compositor->SetChannels(compositeChannels);
  compositor->SetGamma(gamma);
  compositor->SetBlendMode(blend == MultiComponentBlendProperty::Maximum ? vtkM2aiaMultiComponentCompositeFilter::Maximum
                                                                         : vtkM2aiaMultiComponentCompositeFilter::Additive);

  // Route the composite through the level window filter: it clips the slice to the image bounds,
  // and the 3D view takes its texture from this filter.
  localStorage->m_LevelWindowFilter->SetInputConnection(compositor->GetOutputPort());
  localStorage->m_LevelWindowFilter->SetLookupTable(storage->m_IdentityLookupTable);
}
