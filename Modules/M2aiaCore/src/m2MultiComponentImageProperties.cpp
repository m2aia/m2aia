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

std::string m2::multicomponent::ChannelPropertyName(unsigned int component, const std::string &name)
{
  return "m2aia.multicomponent.channel." + std::to_string(component) + "." + name;
}

// Each enumeration falls back to its first value if the given value is not valid.
#define M2_MULTICOMPONENT_ENUM_CONSTRUCTORS(Class, AddValues, DefaultValue)                                            \
  m2::Class::Class()                                                                                                   \
  {                                                                                                                    \
    AddValues();                                                                                                       \
    SetValue(static_cast<IdType>(DefaultValue));                                                                       \
  }                                                                                                                    \
  m2::Class::Class(const IdType &value)                                                                                \
  {                                                                                                                    \
    AddValues();                                                                                                       \
    SetValue(IsValidEnumerationValue(value) ? value : static_cast<IdType>(DefaultValue));                             \
  }                                                                                                                    \
  m2::Class::Class(const std::string &value)                                                                           \
  {                                                                                                                    \
    AddValues();                                                                                                       \
    if (IsValidEnumerationValue(value))                                                                                \
      SetValue(value);                                                                                                 \
    else                                                                                                               \
      SetValue(static_cast<IdType>(DefaultValue));                                                                     \
  }

M2_MULTICOMPONENT_ENUM_CONSTRUCTORS(MultiComponentModeProperty, AddModes, Single)
M2_MULTICOMPONENT_ENUM_CONSTRUCTORS(MultiComponentRangeStrategyProperty, AddStrategies, Auto)
M2_MULTICOMPONENT_ENUM_CONSTRUCTORS(MultiComponentBlendProperty, AddBlends, Additive)

#undef M2_MULTICOMPONENT_ENUM_CONSTRUCTORS

void m2::MultiComponentModeProperty::AddModes()
{
  AddEnum("single", Single);
  AddEnum("rgb", RGB);
  AddEnum("composite", Composite);
}

void m2::MultiComponentRangeStrategyProperty::AddStrategies()
{
  AddEnum("auto", Auto);
  AddEnum("percentile", Percentile);
  AddEnum("minmax", MinMax);
  AddEnum("native", Native);
}

void m2::MultiComponentBlendProperty::AddBlends()
{
  AddEnum("additive", Additive);
  AddEnum("maximum", Maximum);
}
