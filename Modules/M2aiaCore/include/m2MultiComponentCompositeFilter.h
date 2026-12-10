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
#include <array>
#include <vector>
#include <vtkThreadedImageAlgorithm.h>

/**
 * @brief Blends selected components of a multi component image into an RGB image (unsigned char, 3 components).
 *
 * Every channel maps its value range [lower, upper] to [0, 1] (clamped, NaN = 0), applies the gamma and
 * contributes this intensity times its color. The contributions are summed (clamped to 1) or combined by
 * their maximum per color channel. The input may have any scalar type and number of components.
 */
class M2AIACORE_EXPORT vtkM2aiaMultiComponentCompositeFilter : public vtkThreadedImageAlgorithm
{
public:
  struct Channel
  {
    int component = 0;
    double lower = 0.0;
    double upper = 1.0;
    std::array<double, 3> color = {1.0, 1.0, 1.0}; ///< RGB in [0, 1]
  };

  enum BlendMode
  {
    Additive = 0,
    Maximum = 1
  };

  static vtkM2aiaMultiComponentCompositeFilter *New();
  vtkTypeMacro(vtkM2aiaMultiComponentCompositeFilter, vtkThreadedImageAlgorithm);

  void SetChannels(const std::vector<Channel> &channels);
  const std::vector<Channel> &GetChannels() const { return m_Channels; }

  void SetGamma(double gamma);
  double GetGamma() const { return m_Gamma; }

  void SetBlendMode(BlendMode mode);
  BlendMode GetBlendMode() const { return m_BlendMode; }

protected:
  vtkM2aiaMultiComponentCompositeFilter() = default;
  ~vtkM2aiaMultiComponentCompositeFilter() override = default;

  int RequestInformation(vtkInformation *request,
                         vtkInformationVector **inputVector,
                         vtkInformationVector *outputVector) override;

  void ThreadedExecute(vtkImageData *inData, vtkImageData *outData, int extent[6], int threadId) override;

private:
  vtkM2aiaMultiComponentCompositeFilter(const vtkM2aiaMultiComponentCompositeFilter &) = delete;
  void operator=(const vtkM2aiaMultiComponentCompositeFilter &) = delete;

  std::vector<Channel> m_Channels;
  double m_Gamma = 1.0;
  BlendMode m_BlendMode = Additive;
};
