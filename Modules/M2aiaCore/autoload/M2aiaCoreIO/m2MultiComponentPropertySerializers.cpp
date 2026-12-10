/*===================================================================

MSI applications for interactive analysis in MITK (M2aia)

Copyright (c) Jonas Cordes.

All rights reserved.

This software is distributed WITHOUT ANY WARRANTY; without
even the implied warranty of MERCHANTABILITY or FITNESS FOR
A PARTICULAR PURPOSE.

See LICENSE.txt or https://www.github.com/jtfcordes/m2aia for details.

===================================================================*/

#include <m2MultiComponentImageProperties.h>
#include <mitkEnumerationPropertySerializer.h>
#include <mitkSerializerMacros.h>
#include <tinyxml2.h>

// Scene files look up "<GetNameOfClass()>Serializer", so the serializers carry the property class names.
#define M2_REGISTER_ENUM_PROPERTY_SERIALIZER(classname)                                                                \
  namespace mitk                                                                                                       \
  {                                                                                                                    \
    class classname##Serializer : public EnumerationPropertySerializer                                                 \
    {                                                                                                                  \
    public:                                                                                                            \
      mitkClassMacro(classname##Serializer, EnumerationPropertySerializer);                                            \
      itkFactorylessNewMacro(Self);                                                                                    \
      itkCloneMacro(Self);                                                                                             \
                                                                                                                       \
      BaseProperty::Pointer Deserialize(const tinyxml2::XMLElement *element) override                                  \
      {                                                                                                                \
        if (element == nullptr || element->Attribute("value") == nullptr)                                             \
          return nullptr;                                                                                              \
        return m2::classname::New(std::string(element->Attribute("value"))).GetPointer();                              \
      }                                                                                                                \
                                                                                                                       \
    protected:                                                                                                         \
      classname##Serializer() = default;                                                                               \
      ~classname##Serializer() override = default;                                                                     \
    };                                                                                                                 \
  }                                                                                                                    \
  MITK_REGISTER_SERIALIZER(classname##Serializer)

M2_REGISTER_ENUM_PROPERTY_SERIALIZER(MultiComponentModeProperty);
M2_REGISTER_ENUM_PROPERTY_SERIALIZER(MultiComponentRangeStrategyProperty);
M2_REGISTER_ENUM_PROPERTY_SERIALIZER(MultiComponentBlendProperty);
