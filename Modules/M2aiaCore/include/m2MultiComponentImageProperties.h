/*===================================================================

MSI applications for interactive analysis in MITK (M2aia)

Copyright (c) Jonas Cordes.

All rights reserved.

This software is distributed WITHOUT ANY WARRANTY; without
even the implied warranty of MERCHANTABILITY or FITNESS FOR
A PARTICULAR PURPOSE.

See LICENSE.txt or https://www.github.com/jtfcordes/m2aia for details.

===================================================================*/

#pragma once

#include <M2aiaCoreExports.h>
#include <mitkEnumerationProperty.h>
#include <string>

namespace m2
{
  /**
   * @brief Node properties of m2::MultiComponentImageVtkMapper2D.
   *
   * Channel properties are named "m2aia.multicomponent.channel.<component>.<name>", see ChannelPropertyName().
   * The range that is shared by all channels is the standard "levelwindow" property of the node, so the
   * level window widget of the workbench changes the contrast of all channels at once.
   */
  namespace multicomponent
  {
    constexpr const char *ModePropertyName = "m2aia.multicomponent.mode";
    /// Comma separated component indices, e.g. "0,1,2"; in mode "rgb" the first three are red, green, blue.
    constexpr const char *ChannelsPropertyName = "m2aia.multicomponent.channels";
    constexpr const char *BlendPropertyName = "m2aia.multicomponent.blend";
    /// Normalized intensities v in [0, 1] are shown as v^gamma.
    constexpr const char *GammaPropertyName = "m2aia.multicomponent.gamma";

    constexpr const char *RangeStrategyPropertyName = "m2aia.multicomponent.range.strategy";
    /// Percentiles (in %) used by the range strategy "percentile".
    constexpr const char *RangeLowerPercentilePropertyName = "m2aia.multicomponent.range.lower_percentile";
    constexpr const char *RangeUpperPercentilePropertyName = "m2aia.multicomponent.range.upper_percentile";
    /// true: one range ("levelwindow") for all channels; false: one range per channel.
    constexpr const char *RangeSharedPropertyName = "m2aia.multicomponent.range.shared";
    /// Settings of the last range estimation; the ranges are estimated again when the settings change.
    constexpr const char *RangeEstimatedForPropertyName = "m2aia.multicomponent.range.estimated_for";

    /// The shared range; this is the level window that the workbench widget edits.
    constexpr const char *SharedLevelWindowPropertyName = "levelwindow";

    constexpr const char *ChannelColorName = "color";             ///< ColorProperty, used in mode "composite"
    constexpr const char *ChannelVisibleName = "visible";         ///< BoolProperty
    constexpr const char *ChannelLevelWindowName = "levelwindow"; ///< LevelWindowProperty, used if the range is not shared

    /// "m2aia.multicomponent.channel.<component>.<name>"
    M2AIACORE_EXPORT std::string ChannelPropertyName(unsigned int component, const std::string &name);
  } // namespace multicomponent

  /// How the components of a multi component image are shown.
  class M2AIACORE_EXPORT MultiComponentModeProperty : public mitk::EnumerationProperty
  {
  public:
    enum Mode : IdType
    {
      Single = 0,   ///< MITK default: one component ("Image.Displayed Component") or RGB(A) pixels
      RGB = 1,      ///< the first three listed components are red, green and blue
      Composite = 2 ///< all listed components are blended, each in its own color
    };

    mitkClassMacro(MultiComponentModeProperty, mitk::EnumerationProperty);
    itkFactorylessNewMacro(Self);
    mitkNewMacro1Param(MultiComponentModeProperty, const IdType &);
    mitkNewMacro1Param(MultiComponentModeProperty, const std::string &);

    Mode GetMode() const { return static_cast<Mode>(GetValueAsId()); }

    using BaseProperty::operator=;

  protected:
    MultiComponentModeProperty();
    MultiComponentModeProperty(const IdType &value);
    MultiComponentModeProperty(const std::string &value);
    MultiComponentModeProperty(const MultiComponentModeProperty &other) = default;
    mitkCloneMacro(Self);

  private:
    void AddModes();
  };

  /// How a display range is estimated from the image values.
  class M2AIACORE_EXPORT MultiComponentRangeStrategyProperty : public mitk::EnumerationProperty
  {
  public:
    enum Strategy : IdType
    {
      Auto = 0,       ///< "native" for unsigned char images, "percentile" otherwise
      Percentile = 1, ///< ignore the darkest and brightest values (see the percentile properties)
      MinMax = 2,     ///< smallest and largest value
      Native = 3      ///< value range of the pixel type for integer images (e.g. 0..255), "minmax" otherwise
    };

    mitkClassMacro(MultiComponentRangeStrategyProperty, mitk::EnumerationProperty);
    itkFactorylessNewMacro(Self);
    mitkNewMacro1Param(MultiComponentRangeStrategyProperty, const IdType &);
    mitkNewMacro1Param(MultiComponentRangeStrategyProperty, const std::string &);

    Strategy GetStrategy() const { return static_cast<Strategy>(GetValueAsId()); }

    using BaseProperty::operator=;

  protected:
    MultiComponentRangeStrategyProperty();
    MultiComponentRangeStrategyProperty(const IdType &value);
    MultiComponentRangeStrategyProperty(const std::string &value);
    MultiComponentRangeStrategyProperty(const MultiComponentRangeStrategyProperty &other) = default;
    mitkCloneMacro(Self);

  private:
    void AddStrategies();
  };

  /// How the channel colors are combined in mode "composite".
  class M2AIACORE_EXPORT MultiComponentBlendProperty : public mitk::EnumerationProperty
  {
  public:
    enum Blend : IdType
    {
      Additive = 0, ///< sum of the channel colors, clamped to white
      Maximum = 1   ///< per color channel the brightest contribution
    };

    mitkClassMacro(MultiComponentBlendProperty, mitk::EnumerationProperty);
    itkFactorylessNewMacro(Self);
    mitkNewMacro1Param(MultiComponentBlendProperty, const IdType &);
    mitkNewMacro1Param(MultiComponentBlendProperty, const std::string &);

    Blend GetBlend() const { return static_cast<Blend>(GetValueAsId()); }

    using BaseProperty::operator=;

  protected:
    MultiComponentBlendProperty();
    MultiComponentBlendProperty(const IdType &value);
    MultiComponentBlendProperty(const std::string &value);
    MultiComponentBlendProperty(const MultiComponentBlendProperty &other) = default;
    mitkCloneMacro(Self);

  private:
    void AddBlends();
  };
} // namespace m2
