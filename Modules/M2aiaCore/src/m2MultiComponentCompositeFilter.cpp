/*===================================================================

MSI applications for interactive analysis in MITK (M2aia)

Copyright (c) Jonas Cordes.

All rights reserved.

This software is distributed WITHOUT ANY WARRANTY; without
even the implied warranty of MERCHANTABILITY or FITNESS FOR
A PARTICULAR PURPOSE.

See LICENSE.txt or https://www.github.com/jtfcordes/m2aia for details.

===================================================================*/

#include <m2MultiComponentCompositeFilter.h>

#include <algorithm>
#include <cmath>
#include <vtkDataObject.h>
#include <vtkImageData.h>
#include <vtkImageIterator.h>
#include <vtkInformation.h>
#include <vtkInformationVector.h>
#include <vtkObjectFactory.h>

vtkStandardNewMacro(vtkM2aiaMultiComponentCompositeFilter);

namespace
{
  template <class T>
  void Composite(const vtkM2aiaMultiComponentCompositeFilter *self,
                 vtkImageData *inData,
                 vtkImageData *outData,
                 int extent[6])
  {
    const auto &channels = self->GetChannels();
    const double gamma = self->GetGamma();
    const bool additive = self->GetBlendMode() == vtkM2aiaMultiComponentCompositeFilter::Additive;
    const int numberOfComponents = inData->GetNumberOfScalarComponents();

    // per channel: v' = (v - lower) * scale
    std::vector<double> scales(channels.size());
    for (size_t k = 0; k < channels.size(); ++k)
    {
      const double width = channels[k].upper - channels[k].lower;
      scales[k] = width > 0 ? 1.0 / width : 0.0;
    }

    vtkImageIterator<T> inputIt(inData, extent);
    vtkImageIterator<unsigned char> outputIt(outData, extent);
    while (!outputIt.IsAtEnd())
    {
      const T *in = inputIt.BeginSpan();
      unsigned char *out = outputIt.BeginSpan();
      unsigned char *outEnd = outputIt.EndSpan();
      for (; out != outEnd; in += numberOfComponents, out += 3)
      {
        double rgb[3] = {0.0, 0.0, 0.0};
        for (size_t k = 0; k < channels.size(); ++k)
        {
          const auto &channel = channels[k];
          const double value = static_cast<double>(in[channel.component]);
          double v;
          if (std::isnan(value))
            v = 0.0;
          else if (scales[k] > 0)
            v = std::clamp((value - channel.lower) * scales[k], 0.0, 1.0);
          else
            v = value > channel.lower ? 1.0 : 0.0;
          if (gamma != 1.0 && v > 0.0)
            v = std::pow(v, gamma);

          for (int c = 0; c < 3; ++c)
          {
            const double contribution = v * channel.color[c];
            rgb[c] = additive ? rgb[c] + contribution : std::max(rgb[c], contribution);
          }
        }
        for (int c = 0; c < 3; ++c)
          out[c] = static_cast<unsigned char>(std::lround(255.0 * std::clamp(rgb[c], 0.0, 1.0)));
      }
      inputIt.NextSpan();
      outputIt.NextSpan();
    }
  }
} // namespace

void vtkM2aiaMultiComponentCompositeFilter::SetChannels(const std::vector<Channel> &channels)
{
  m_Channels = channels;
  this->Modified();
}

void vtkM2aiaMultiComponentCompositeFilter::SetGamma(double gamma)
{
  if (gamma > 0 && gamma != m_Gamma)
  {
    m_Gamma = gamma;
    this->Modified();
  }
}

void vtkM2aiaMultiComponentCompositeFilter::SetBlendMode(BlendMode mode)
{
  if (mode != m_BlendMode)
  {
    m_BlendMode = mode;
    this->Modified();
  }
}

int vtkM2aiaMultiComponentCompositeFilter::RequestInformation(vtkInformation *request,
                                                              vtkInformationVector **inputVector,
                                                              vtkInformationVector *outputVector)
{
  this->CopyInputArrayAttributesToOutput(request, inputVector, outputVector);
  vtkDataObject::SetPointDataActiveScalarInfo(outputVector->GetInformationObject(0), VTK_UNSIGNED_CHAR, 3);
  return 1;
}

void vtkM2aiaMultiComponentCompositeFilter::ThreadedExecute(vtkImageData *inData,
                                                            vtkImageData *outData,
                                                            int extent[6],
                                                            int /*threadId*/)
{
  const int numberOfComponents = inData->GetNumberOfScalarComponents();
  for (const auto &channel : m_Channels)
  {
    if (channel.component < 0 || channel.component >= numberOfComponents)
    {
      vtkErrorMacro(<< "Component " << channel.component << " does not exist (" << numberOfComponents
                    << " components)");
      return;
    }
  }

  switch (inData->GetScalarType())
  {
    vtkTemplateMacro(Composite<VTK_TT>(this, inData, outData, extent));
    default:
      vtkErrorMacro(<< "Unknown scalar type");
  }
}
