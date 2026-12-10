/*===================================================================

Mass Spectrometry Imaging applications for interactive
analysis in MITK (M2aia)

Copyright (c) Jonas Cordes, Hochschule Mannheim.
Division of Medical Informatics.
All rights reserved.

This software is distributed WITHOUT ANY WARRANTY; without
even the implied warranty of MERCHANTABILITY or FITNESS FOR
A PARTICULAR PURPOSE.

See LICENSE.txt for details.

===================================================================*/

#include "m2DataToolsView.h"

#include <QmitkRenderWindow.h>
#include <m2ImzMLSpectrumImage.h>
#include <m2SpectrumImage.h>
#include <m2UIUtils.h>
#include <mitkLabelSetImage.h>
#include <mitkLayoutAnnotationRenderer.h>
#include <mitkLookupTableProperty.h>
#include <mitkNodePredicateAnd.h>
#include <mitkNodePredicateDataType.h>
#include <mitkNodePredicateNot.h>
#include <mitkNodePredicateProperty.h>
#include <mitkNodePredicateFunction.h>
#include <mitkPointSet.h>

#include <algorithm>
#include <set>

const std::string m2DataToolsView::VIEW_ID = "org.mitk.views.m2.DataTools";

namespace
{
  /**
   * @brief Add data and every object that carries its own copy of its geometry.
   *
   * A segmentation's group images hold cloned geometries (the 2D mapper reslices each group with
   * its own), and a spectrum image owns its index image, mask, points and cached normalization
   * images, which are not always part of the data storage but are shown later.
   */
  void CollectOwnedData(mitk::BaseData *data, std::vector<mitk::BaseData *> &out)
  {
    if (nullptr == data || std::find(out.begin(), out.end(), data) != out.end())
      return;
    out.push_back(data);

    if (auto segmentation = dynamic_cast<mitk::MultiLabelSegmentation *>(data))
      for (unsigned int group = 0; group < segmentation->GetNumberOfGroups(); ++group)
        CollectOwnedData(segmentation->GetGroupImage(group), out);

    if (auto spectrumImage = dynamic_cast<m2::SpectrumImage *>(data))
    {
      CollectOwnedData(spectrumImage->GetIndexImage(), out);
      CollectOwnedData(spectrumImage->GetMultilabelSegmentation(), out);
      CollectOwnedData(spectrumImage->GetShiftImage(), out);
      CollectOwnedData(spectrumImage->GetPoints(), out);
      for (auto &kv : spectrumImage->GetNormalizationImages())
        CollectOwnedData(kv.second, out);
    }
  }

  /**
   * @brief Translate a node, the data it owns and all of its descendants by the same vector.
   *
   * Children are moved by the parent's offset instead of being set to the parent's origin, so a
   * child whose geometry differs from the parent's keeps its relative position. Point sets are
   * moved through their geometry, which also holds when that geometry is not the identity.
   */
  void TranslateNode(mitk::DataStorage *storage, const mitk::DataNode *node, const mitk::Vector3D &delta)
  {
    std::vector<mitk::BaseData *> data;
    CollectOwnedData(node->GetData(), data);

    // Keep the returned smart pointer alive. Iterating over *GetDerivations(...) directly would
    // free the set before the first iteration, the lifetime of the temporary is not extended.
    auto descendants = storage->GetDerivations(node, nullptr, false);
    for (const auto &child : *descendants)
      CollectOwnedData(child->GetData(), data);

    // A geometry shared by several data objects must be moved only once.
    std::set<mitk::BaseGeometry *> moved;
    for (auto d : data)
    {
      auto timeGeometry = d->GetTimeGeometry();
      if (nullptr == timeGeometry)
        continue;
      for (mitk::TimeStepType step = 0; step < timeGeometry->CountTimeSteps(); ++step)
      {
        auto geometry = timeGeometry->GetGeometryForTimeStep(step);
        if (geometry.IsNotNull() && moved.insert(geometry.GetPointer()).second)
          geometry->Translate(delta);
      }
      timeGeometry->UpdateBoundingBox();
      d->Modified();
    }
  }

  /// @brief Move a node so that its data's origin ends up at origin, together with everything it owns.
  void MoveNodeToOrigin(mitk::DataStorage *storage, const mitk::DataNode *node, const mitk::Point3D &origin)
  {
    auto data = node->GetData();
    if (nullptr == data || nullptr == data->GetGeometry())
      return;
    TranslateNode(storage, node, origin - data->GetGeometry()->GetOrigin());
  }

  /// @brief Whether a node is a parent image: an image without a source node that is not a helper object.
  bool IsParentImageNode(mitk::DataStorage *storage, const mitk::DataNode *node)
  {
    if (nullptr == node || nullptr == dynamic_cast<mitk::Image *>(node->GetData()))
      return false;
    bool isHelper = false;
    if (node->GetBoolProperty("helper object", isHelper) && isHelper)
      return false;
    return storage->GetSources(node)->empty();
  }

  /**
   * @brief Restore the origin of every spectrum image from its absolute position offset properties.
   *
   * Shared by the reset buttons of the tiling and the alignment section, both restore the very
   * same state.
   */
  void ResetOriginsFromProperties(mitk::DataStorage *storage)
  {
    auto allNodes = m2::UIUtils::AllNodes(storage);
    for (auto node : *allNodes)
    {
      auto image = dynamic_cast<m2::SpectrumImage *>(node->GetData());
      if (nullptr == image)
        continue;

      mitk::Point3D origin;
      origin[0] = image->GetPropertyValue<double>("[IMS:1000053] absolute position offset x", 0);
      origin[1] = image->GetPropertyValue<double>("[IMS:1000054] absolute position offset y", 0);
      origin[2] = image->GetPropertyValue<double>("absolute position offset z", 0);

      MoveNodeToOrigin(storage, node, origin);
    }
  }
} // namespace

void m2DataToolsView::CreateQtPartControl(QWidget *parent)
{
  // create GUI widgets from the Qt Designer's .ui file
  m_Controls.setupUi(parent);
  m_Parent = parent;

  {
    m_Controls.ReferenceLevelWindowSelection->SetDataStorage(GetDataStorage());
    m_Controls.ReferenceLevelWindowSelection->SetNodePredicate(
      mitk::NodePredicateAnd::New(mitk::TNodePredicateDataType<mitk::Image>::New(),
                                  mitk::NodePredicateNot::New(mitk::NodePredicateProperty::New("helper object"))));
    m_Controls.ReferenceLevelWindowSelection->SetSelectionIsOptional(true);
    m_Controls.ReferenceLevelWindowSelection->SetEmptyInfo(QString("Reference image selection"));
    m_Controls.ReferenceLevelWindowSelection->SetPopUpTitel(QString("Image"));

    m_Controls.ReferenceSelectionForScaleBar->SetDataStorage(GetDataStorage());
    m_Controls.ReferenceSelectionForScaleBar->SetNodePredicate(
      mitk::NodePredicateAnd::New(mitk::TNodePredicateDataType<mitk::Image>::New(),
                                  mitk::NodePredicateNot::New(mitk::NodePredicateProperty::New("helper object"))));
    m_Controls.ReferenceSelectionForScaleBar->SetSelectionIsOptional(true);
    m_Controls.ReferenceSelectionForScaleBar->SetEmptyInfo(QString("Reference image selection"));
    m_Controls.ReferenceSelectionForScaleBar->SetPopUpTitel(QString("Image"));

    auto isParentImage = mitk::NodePredicateFunction::New(
      [this](const mitk::DataNode *node) { return IsParentImageNode(GetDataStorage(), node); });

    m_Controls.alignImageSelection->SetDataStorage(GetDataStorage());
    m_Controls.alignImageSelection->SetNodePredicate(isParentImage);
    m_Controls.alignImageSelection->SetSelectionIsOptional(true);
    m_Controls.alignImageSelection->SetEmptyInfo(QString("Select images to align"));
    m_Controls.alignImageSelection->SetPopUpTitel(QString("Images"));

    m_Controls.tilingImageSelection->SetDataStorage(GetDataStorage());
    m_Controls.tilingImageSelection->SetNodePredicate(isParentImage);
    m_Controls.tilingImageSelection->SetSelectionIsOptional(true);
    m_Controls.tilingImageSelection->SetEmptyInfo(QString("Select images to tile"));
    m_Controls.tilingImageSelection->SetPopUpTitel(QString("Images"));
  }

  // disable reference point set
  m_Controls.refPointSetGroup->setVisible(false);

  connect(m_Controls.btnEqualizeLW, &QAbstractButton::clicked, this, &m2DataToolsView::OnEqualizeLW);
  connect(m_Controls.resetTiling, &QAbstractButton::clicked, this, &m2DataToolsView::OnResetTiling);
  connect(m_Controls.applyTiling, &QAbstractButton::clicked, this, &m2DataToolsView::OnApplyTiling);
  connect(m_Controls.alignImages, &QAbstractButton::clicked, this, &m2DataToolsView::OnAlignImages);
  connect(m_Controls.resetAlignImages, &QAbstractButton::clicked, this, &m2DataToolsView::OnResetAlignment);
  m_Controls.ReferenceSelectionForScaleBar->setEnabled(true);

  connect(m_Controls.ScaleBar,
          &QGroupBox::toggled,
          this,
          [this](bool state)
          {
            if (state && !m_Controls.ReferenceSelectionForScaleBar->GetSelectedNode())
            {
              m_Controls.ScaleBar->setChecked(false);
              return;
            }
            // m_Controls.sclaeBarLabel->setEnabled(true);
            m_Controls.ReferenceSelectionForScaleBar->setEnabled(true);
            m_ColorBarAnnotations[0]->SetVisibility(state);
            UpdateColorBarAndRenderWindows();
            RequestRenderWindowUpdate();
          });

  this->m_ColorBarAnnotations.clear();
  for (int i = 0; i < 2; ++i)
  {
    auto cbAnnotation = mitk::ColorBarAnnotation::New();
    this->m_ColorBarAnnotations.push_back(cbAnnotation);
    cbAnnotation->SetFontSize(20);
    cbAnnotation->SetOrientation(1);
    cbAnnotation->SetVisibility(0);

    m_Controls.scaleBarFontSize->setValue(cbAnnotation->GetFontSize());
    m_Controls.scaleBarOrientation->setCurrentIndex(cbAnnotation->GetOrientation());
    // m_Controls.scaleBarLenght->setValue(cbAnnotation->GetLenght());
    // m_Controls.scaleBarWidth->setValue(cbAnnotation->GetWidth());

    connect(m_Controls.scaleBarFontSize,
            &QSlider::sliderMoved,
            this,
            [this, i](int pos)
            {
              m_ColorBarAnnotations[i]->SetFontSize(pos);
              UpdateColorBarAndRenderWindows();
              RequestRenderWindowUpdate();
            });

    connect(m_Controls.scaleBarLenght,
            &QSlider::sliderMoved,
            this,
            [this, i](int pos)
            {
              Q_UNUSED(pos)
              // m_ColorBarAnnotations[i]->SetLength(pos);
              UpdateColorBarAndRenderWindows();
              RequestRenderWindowUpdate();
            });

    connect(m_Controls.scaleBarWidth,
            &QSlider::sliderMoved,
            this,
            [this, i](int pos)
            {
              Q_UNUSED(pos)
              // m_ColorBarAnnotations[i]->SetWidth(pos);
              UpdateColorBarAndRenderWindows();
              RequestRenderWindowUpdate();
            });

    connect(m_Controls.scaleBarOrientation,
            qOverload<int>(&QComboBox::currentIndexChanged),
            this,
            [this, i](int pos)
            {
              m_ColorBarAnnotations[i]->SetOrientation(pos);
              UpdateColorBarAndRenderWindows();
              RequestRenderWindowUpdate();
            });
  }
}

void m2DataToolsView::OnAlignImages()
{
  auto storage = GetDataStorage();

  // Only parent images are aligned; sidecar images move with them in MoveNodeToOrigin.
  std::vector<mitk::DataNode::ConstPointer> nodes;
  for (const auto &node : m_Controls.alignImageSelection->GetSelectedNodesStdVector())
    if (IsParentImageNode(storage, node))
      nodes.push_back(node);

  if (nodes.empty())
    return;

  // The reference is the image with the largest world-space bounding-box diagonal
  mitk::DataNode::ConstPointer referenceNode = nullptr;
  double maxExtent = 0.0;
  for (const auto &node : nodes)
  {
    const auto geometry = node->GetData()->GetGeometry();
    double extent = 0.0;
    for (unsigned int i = 0; i < 3; ++i)
      extent += geometry->GetExtentInMM(i) * geometry->GetExtentInMM(i);
    extent = std::sqrt(extent);

    if (extent > maxExtent)
    {
      maxExtent = extent;
      referenceNode = node;
    }
  }

  if (!referenceNode)
    return;

  // Move the reference image origin to coordinate system origin (0,0,0)
  mitk::Point3D newRefOrigin;
  newRefOrigin.Fill(0.0);
  MoveNodeToOrigin(storage, referenceNode, newRefOrigin);

  const mitk::Point3D referenceCenter = referenceNode->GetData()->GetGeometry()->GetCenter();

  // Shift every other selected image so that its centre ends up on the reference centre
  for (const auto &node : nodes)
  {
    if (node == referenceNode)
      continue;
    TranslateNode(storage, node, referenceCenter - node->GetData()->GetGeometry()->GetCenter());
  }

  mitk::RenderingManager::GetInstance()->InitializeViewsByBoundingObjects(storage);
}

void m2DataToolsView::OnResetAlignment()
{
  ResetOriginsFromProperties(GetDataStorage());
  mitk::RenderingManager::GetInstance()->InitializeViewsByBoundingObjects(this->GetDataStorage());
}

void m2DataToolsView::OnResetTiling()
{
  ResetOriginsFromProperties(GetDataStorage());
  mitk::RenderingManager::GetInstance()->InitializeViewsByBoundingObjects(this->GetDataStorage());
}

void m2DataToolsView::OnEqualizeLW()
{
  
  auto allNodes = GetDataStorage()->GetSubset(m_Controls.ReferenceLevelWindowSelection->GetNodePredicate());
  // m2::UIUtils::AllNodes(GetDataStorage());

  if (auto node = this->m_Controls.ReferenceLevelWindowSelection->GetSelectedNode())
  {
    mitk::LevelWindow lw_ref;
    node->GetLevelWindow(lw_ref);

    for (auto &n : *allNodes)
      n->SetLevelWindow(lw_ref);
  }

  RequestRenderWindowUpdate();
}

void m2DataToolsView::OnApplyTiling()
{
  auto storage = GetDataStorage();
  const auto rows = m_Controls.mosaicRows->value();

  // Only parent images are tiled; sidecar images move with them in TranslateNode.
  std::vector<mitk::DataNode::ConstPointer> nodes;
  for (const auto &node : m_Controls.tilingImageSelection->GetSelectedNodesStdVector())
    if (IsParentImageNode(storage, node))
      nodes.push_back(node);

  const int nodesInRow = std::ceil(nodes.size() / double(rows));
  if (nodesInRow < 1)
    return;

  std::sort(nodes.begin(),
            nodes.end(),
            [](const mitk::DataNode::ConstPointer &a, const mitk::DataNode::ConstPointer &b) -> bool
            { return a->GetName().compare(b->GetName()) < 0; });

  // Cells are sized by the largest world-space bounding box, so rotated or mirrored images, and
  // images with different pixel spacings, get the same tile size and do not overlap.
  auto worldBounds = [](const mitk::DataNode *node)
  { return node->GetData()->GetGeometry()->CalculateBoundingBoxRelativeToTransform(nullptr); };

  double cellWidth = 0.0, cellHeight = 0.0;
  for (const auto &node : nodes)
  {
    const auto box = worldBounds(node);
    cellWidth = std::max(cellWidth, box->GetMaximum()[0] - box->GetMinimum()[0]);
    cellHeight = std::max(cellHeight, box->GetMaximum()[1] - box->GetMinimum()[1]);
  }

  int i = 0;
  for (const auto &node : nodes)
  {
    // Put the centre of the image's world bounding box on the cell centre and its origin on z = 0
    const auto boxCenter = worldBounds(node)->GetCenter();
    mitk::Vector3D delta;
    delta[0] = cellWidth * ((i % nodesInRow) + 0.5) - boxCenter[0];
    delta[1] = cellHeight * ((i / nodesInRow) + 0.5) - boxCenter[1];
    delta[2] = -node->GetData()->GetGeometry()->GetOrigin()[2];

    TranslateNode(storage, node, delta);
    ++i;
  }
  mitk::RenderingManager::GetInstance()->InitializeViewsByBoundingObjects(storage);
}

void m2DataToolsView::UpdateColorBarAndRenderWindows()
{
  mitk::ColorBarAnnotation::Pointer cbAnnotation;
  auto lookuptabel = mitk::LookupTableProperty::New();

  cbAnnotation = m_ColorBarAnnotations[0];

  auto renderer = GetRenderWindowPart()->GetQmitkRenderWindow("axial")->GetRenderer();
  mitk::LayoutAnnotationRenderer::AddAnnotation(cbAnnotation, renderer);

  auto node = this->m_Controls.ReferenceSelectionForScaleBar->GetSelectedNode();
  if (node)
  {
    if (node->GetProperty(lookuptabel, "LookupTable"))
      cbAnnotation->SetLookupTable(lookuptabel->GetValue()->GetVtkLookupTable());
  }
}

void m2DataToolsView::UpdateLevelWindow(const mitk::DataNode *node)
{
  if (auto msImageBase = dynamic_cast<mitk::Image *>(node->GetData()))
  {
    mitk::LevelWindow lw;
    node->GetLevelWindow(lw);
    lw.SetAuto(msImageBase);
    const_cast<mitk::DataNode *>(node)->SetLevelWindow(lw);
  }
}
