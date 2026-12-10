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
#include <m2MultiComponentImageProperties.h>
#include <mitkImageVtkMapper2D.h>
#include <mitkLocalStorageHandler.h>
#include <vtkSmartPointer.h>
#include <vector>

class vtkLookupTable;
class vtkM2aiaMultiComponentCompositeFilter;

namespace m2
{
  /**
   * @brief 2D mapper for images with more than one component (vector images, RGB(A), embeddings).
   *
   * In mode "single" (default) the image is rendered exactly like mitk::ImageVtkMapper2D does.
   * In the modes "rgb" and "composite" the listed components are blended into an RGB slice, which is
   * passed through the level window filter of the superclass with an identity table, so clipping at the
   * image border and the textured planes in the 3D view work as for every other image.
   *
   * Display ranges are estimated from the whole image (sub-sampled) the first time they are needed and
   * stored as LevelWindowProperty: the shared range in "levelwindow" (edited by the level window widget),
   * per-channel ranges in "m2aia.multicomponent.channel.<i>.levelwindow". They are estimated again when
   * the channels or range settings change. All properties are listed in m2MultiComponentImageProperties.h.
   */
  class M2AIACORE_EXPORT MultiComponentImageVtkMapper2D : public mitk::ImageVtkMapper2D
  {
  public:
    mitkClassMacro(MultiComponentImageVtkMapper2D, mitk::ImageVtkMapper2D);
    itkFactorylessNewMacro(Self);
    itkCloneMacro(Self);

    /// true for image nodes with more than one component per pixel.
    static bool IsMultiComponentImageNode(const mitk::DataNode *node);

    /// Adds the m2aia.multicomponent.* properties (mode "single", so the image looks as before).
    static void SetDefaultProperties(mitk::DataNode *node, mitk::BaseRenderer *renderer = nullptr, bool overwrite = false);

    /// Component indices from a comma separated list; invalid and repeated entries are skipped.
    static std::vector<unsigned int> ParseChannels(const std::string &channels, unsigned int numberOfComponents);

    struct ValueRange
    {
      double min = 0.0;   ///< smallest sampled value
      double max = 1.0;   ///< largest sampled value
      double lower = 0.0; ///< shown as black
      double upper = 1.0; ///< shown in full channel color
    };

    /**
     * @brief Estimate display ranges of the given components of time step t (sub-sampled to ~1M values per component).
     * @return One range for all components if shared is true, otherwise one range per component.
     */
    static std::vector<ValueRange> EstimateRanges(const mitk::Image *image,
                                                  unsigned int timeStep,
                                                  const std::vector<unsigned int> &components,
                                                  MultiComponentRangeStrategyProperty::Strategy strategy,
                                                  double lowerPercentile,
                                                  double upperPercentile,
                                                  bool shared);

    /// Default channel color for the n-th listed component in mode "composite".
    static mitk::Color DefaultChannelColor(unsigned int position);

  protected:
    MultiComponentImageVtkMapper2D() = default;
    ~MultiComponentImageVtkMapper2D() override = default;

    void GenerateDataForRenderer(mitk::BaseRenderer *renderer) override;

  private:
    class CompositeStorage : public mitk::Mapper::BaseLocalStorage
    {
    public:
      CompositeStorage();
      ~CompositeStorage() override;
      vtkSmartPointer<vtkM2aiaMultiComponentCompositeFilter> m_Compositor;
      vtkSmartPointer<vtkLookupTable> m_IdentityLookupTable;
    };

    /// Estimate missing or outdated display ranges and store them in the node properties.
    void UpdateDisplayRanges(const std::vector<unsigned int> &channels, bool shared, mitk::BaseRenderer *renderer);

    mitk::LocalStorageHandler<CompositeStorage> m_CompositeLSH;
  };
} // namespace m2
