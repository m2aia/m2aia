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

#include <QmitkAbstractView.h>
#include <QmitkSingleNodeSelectionWidget.h>
#include <QmitkMultiNodeSelectionWidget.h>
#include <mitkImage.h>
#include <mitkLabelSetImage.h>  // defines mitk::MultiLabelSegmentation

#include <ui_ConnectedComponentsViewControls.h>

#include <map>
#include <vector>

class QmitkGroupWidget;

/**
 * @brief MITK plugin view for connected component analysis with group-based
 *        size comparison.
 *
 * Workflow:
 *  1. Select a binary or multilabel segmentation image.
 *  2. Apply optional morphological cleanup (erosion, dilation, closing,
 *     fill holes).
 *  3. Run ITK connected component labeling.
 *  4. Define size-based groups; each group is assigned a color that maps to
 *     mitk::Label entries in the resulting MultiLabelSegmentation.
 *  5. Three groups are automatically suggested from size quantiles.
 */
class QmitkConnectedComponentsView : public QmitkAbstractView
{
  Q_OBJECT

public:
  static const std::string VIEW_ID;
  void CreateQtPartControl(QWidget *parent) override;

private slots:
  // Morphology
  void OnErode();
  void OnDilate();
  void OnClose();
  void OnFillHoles();

  // Connected Components
  void OnCreateConnectedComponents();

  // Groups
  void OnSuggestGroups();
  void OnAddGroup();
  void OnGroupChanged();
  void OnRemoveGroup(QmitkGroupWidget *widget);

  // Apply
  void OnApplyGroups();

  // CSV Export
  void OnExportCSV();

private:
  void SetFocus() override;

  // Helper
  void UpdateGroupCountLabels();
  void ClearGroups();
  void AddGroupWidget(const QString &name, int minSize, int maxSize, const QColor &color, int absoluteMax = 999999);
  mitk::Image::Pointer ApplyMorphologyToImage(mitk::Image::Pointer inputImage, const std::string &operation, int radius);
  mitk::Image* ResolveConnectedComponentImage(mitk::DataNode* node) const;

  /** Commits a morphology result back to the data-node.
   *  - mitk::MultiLabelSegmentation → converts binary result to LabelValueType and
   *    updates group image 0 in-place.
   *  - plain mitk::Image             → replaces node data directly.
   */
  void CommitMorphologyResult(mitk::DataNode *node, mitk::Image::Pointer result);

  /** Returns the workable mitk::Image from the selected node:
   *  - mitk::MultiLabelSegmentation  → GetGroupImage(0)
   *  - plain mitk::Image             → the image itself
   *  - anything else                 → nullptr
   */
  mitk::Image* ResolveInputImage(mitk::DataNode* node) const;

  /** Returns the node whose image is used as the cluster-label image for
   *  group suggestion, group application and CSV export:
   *  - the "_CC" result, if it was computed from the currently selected segmentation
   *    (or nothing is selected);
   *  - otherwise the selected segmentation itself, treated as an existing
   *    connected-component / label image (no "Create connected components" needed).
   */
  mitk::DataNode* ResolveLabelNode() const;

  /** Resolves the label node (see ResolveLabelNode), returns its label image as an
   *  unsigned short image and counts the voxels per label (background 0 excluded).
   *  Also refreshes m_ComponentSizes and the component statistics in the UI.
   *  Shows a message box and returns false on failure.
   */
  bool LoadLabelImage(mitk::DataNode *&labelNode,
                      mitk::Image::Pointer &labelImage,
                      std::map<unsigned short, unsigned long> &labelSizes);

  /** Updates the stats label, group spin-box limits and group match counts
   *  from m_ComponentSizes. */
  void UpdateComponentStats();

  /**
   * Write a CSV file.
   * @param pixelWise  true → one row per voxel; false → one row per cluster (object-wise means).
   */
  void ExportCSV(bool pixelWise);

  // UI
  QWidget *m_Parent = nullptr;
  Ui::ConnectedComponentsViewControls m_Controls;

  // Group widgets list (owned by scroll-area widget)
  std::vector<QmitkGroupWidget *> m_GroupWidgets;

  // Current connected-component result and the segmentation node it was computed from
  mitk::DataNode::Pointer m_CCNode;
  mitk::DataNode::Pointer m_CCSourceNode;

  // Voxel counts of the labels in the current label image, sorted descending
  // (index 0 = largest). Used for group match counts and spin-box limits only.
  std::vector<unsigned long> m_ComponentSizes;

  // Pre-calculated working image (morphology applied, before CC)
  mitk::Image::Pointer m_WorkingImage;
};
