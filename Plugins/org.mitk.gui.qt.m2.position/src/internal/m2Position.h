/*===================================================================

MSI applications for interactive analysis in MITK (M2aia)

Copyright (c) Jonas Cordes.

All rights reserved.

This software is distributed WITHOUT ANY WARRANTY; without
even the implied warranty of MERCHANTABILITY or FITNESS FOR
A PARTICULAR PURPOSE.

See LICENSE.txt or https://www.github.com/jtfcordes/m2aia for details.

===================================================================*/


#ifndef m2Position_h
#define m2Position_h

#include <berryISelectionListener.h>

#include <QmitkAbstractView.h>

#include "ui_m2PositionControls.h"

#include <array>
#include <functional>
#include <vector>

class vtkTransform;

/**
  \brief m2Position

  \warning  This class is not yet documented. Use "git blame" and ask the author to provide basic documentation.

  \sa QmitkAbstractView
  \ingroup ${plugin_target}_internal
*/
class m2Position : public QmitkAbstractView
{
  // this is needed for all Qt objects that should have a Qt meta-object
  // (everything that derives from QObject and wants to have signal/slots)
  Q_OBJECT

public:
  static const std::string VIEW_ID;

protected:
  virtual void CreateQtPartControl(QWidget *parent) override;

  virtual void SetFocus() override;

  /// \brief called by QmitkFunctionality when DataManager's selection has changed
  virtual void OnSelectionChanged(berry::IWorkbenchPart::Pointer source,
                                  const QList<mitk::DataNode::Pointer> &nodes) override;

  /// Rotate around world z, around each image's centre or the selection's shared centre.
  void Rotate(float angleDeg);

  /// Mirror in place across world x (w == 0, left-right) or world y (w == 1, up-down).
  void Mirror(int w);

  void Move(std::array<float,2> vec);

  void ApplySpacing();
  void ApplyOrigin();

  void RefreshGeometryInfo();

private:
  using GeometryModifier = std::function<void(const mitk::DataNode *node, mitk::BaseGeometry *geometry)>;

  /// The node's data, its derived images and segmentations, and every internal image that must
  /// stay aligned with them (segmentation group images, spectrum image mask/index/normalization).
  std::vector<mitk::BaseData *> CollectAlignedData(mitk::DataNode *node) const;

  /// Calls modify once per distinct geometry of the selected nodes and their aligned data, then
  /// updates bounding boxes and the views.
  void ModifySelectedGeometries(const GeometryModifier &modify);

  /// Post-composes a world-space transform, built around the image centre, with every geometry.
  void TransformSelection(const std::function<void(vtkTransform *)> &buildTransform, bool aroundSharedCenter);

  Ui::m2PositionControls m_Controls;
};

#endif // m2Position_h
