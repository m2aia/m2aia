/*===================================================================

MSI applications for interactive analysis in MITK (M2aia)

Copyright (c) Jonas Cordes.

All rights reserved.

This software is distributed WITHOUT ANY WARRANTY; without
even the implied warranty of MERCHANTABILITY or FITNESS FOR
A PARTICULAR PURPOSE.

See LICENSE.txt or https://www.github.com/jtfcordes/m2aia for details.

===================================================================*/

// Blueberry
#include <berryISelectionService.h>
#include <berryIWorkbenchWindow.h>

// Qmitk
#include "m2Position.h"

// Qt
#include <QMessageBox>

// mitk image
#include <mitkImage.h>
#include <mitkImageAccessByItk.h>
#include <mitkNodePredicateDataType.h>
#include <mitkPointSet.h>
#include <mitkRotationOperation.h>
#include <mitkScaleOperation.h>
//#include <mitk>
#include <QGuiApplication>
#include <QShortcut>
#include <tuple>
#include <m2ImzMLSpectrumImage.h>
#include <mitkApplyTransformMatrixOperation.h>
#include <mitkInteractionConst.h>
#include <qpushbutton.h>
#include <mitkRenderingManager.h>
#include <QTableWidgetItem>
#include <vnl/vnl_matrix_fixed.h>
#include <mitkLabelSetImage.h>
#include <mitkNodePredicateOr.h>
#include <m2SpectrumImage.h>
#include <vtkMatrix4x4.h>
#include <vtkSmartPointer.h>
#include <vtkTransform.h>

#include <algorithm>
#include <map>
#include <set>

const std::string m2Position::VIEW_ID = "org.mitk.views.m2.Position";

void m2Position::SetFocus() {}

void m2Position::CreateQtPartControl(QWidget *parent)
{
  // create GUI widgets from the Qt Designer's .ui file
  m_Controls.setupUi(parent);

  QShortcut *scRotateLeft = new QShortcut(QKeySequence(Qt::Key_Q), parent);
  QShortcut *scRotateRight = new QShortcut(QKeySequence(Qt::Key_E), parent);
  QShortcut *scRotatePlus = new QShortcut(QKeySequence(Qt::Key_Plus), parent);
  QShortcut *scRotateMinus = new QShortcut(QKeySequence(Qt::Key_Minus), parent);
  QShortcut *scStepPlus = new QShortcut(QKeySequence(Qt::ControlModifier | Qt::Key_Plus), parent);
  QShortcut *scStepMinus = new QShortcut(QKeySequence(Qt::ControlModifier | Qt::Key_Minus), parent);
  QShortcut *scRotateLeftArrow = new QShortcut(QKeySequence(Qt::Key_L), parent);
  QShortcut *scRotateRightArrow = new QShortcut(QKeySequence(Qt::Key_R), parent);

  connect(m_Controls.btnRotatePlus, &QPushButton::clicked, [this]() { this->Rotate(m_Controls.rotationBox->value()); });
  connect(m_Controls.btnRotateMinus, &QPushButton::clicked, [this]() { this->Rotate(-m_Controls.rotationBox->value()); });
  
  connect(m_Controls.mirrorH, &QPushButton::clicked, [this]() {this->Mirror(0); });
  connect(m_Controls.mirrorV, &QPushButton::clicked, [this]() {this->Mirror(1); });
  
  connect(scRotateLeft, &QShortcut::activated, [this]() { this->Rotate(-m_Controls.rotationBox->value()); });
  connect(scRotateRight, &QShortcut::activated, [this]() { this->Rotate(m_Controls.rotationBox->value()); });
  connect(scRotateLeftArrow, &QShortcut::activated, [this]() { this->Rotate(-m_Controls.rotationBox->value()); });
  connect(scRotateRightArrow, &QShortcut::activated, [this]() { this->Rotate(m_Controls.rotationBox->value()); });

  // Translation: one step width (µm, converted to mm) per click or key press; holding Alt moves 4x as far.
  constexpr float altStepFactor = 4.0f;
  auto move = [this](float dx, float dy, float factor)
  {
    const float step = float(m_Controls.spnBxStepWidth->value() * 10e-4) * factor;
    this->Move({dx * step, dy * step});
  };
  auto clickFactor = [altStepFactor]()
  { return (QGuiApplication::keyboardModifiers() & Qt::AltModifier) ? altStepFactor : 1.0f; };

  const std::array<std::tuple<QPushButton *, float, float>, 4> moveButtons{{{m_Controls.btnLeft, -1.0f, 0.0f},
                                                                            {m_Controls.btnRight, 1.0f, 0.0f},
                                                                            {m_Controls.btnUp, 0.0f, -1.0f},
                                                                            {m_Controls.btnDown, 0.0f, 1.0f}}};
  for (const auto &[button, dx, dy] : moveButtons)
    connect(button, &QPushButton::clicked, [move, clickFactor, dx = dx, dy = dy]() { move(dx, dy, clickFactor()); });

  // A key pressed with Alt is a different key sequence, so every move key gets an Alt variant.
  const std::array<std::tuple<Qt::Key, float, float>, 8> moveKeys{{{Qt::Key_A, -1.0f, 0.0f},
                                                                   {Qt::Key_Left, -1.0f, 0.0f},
                                                                   {Qt::Key_D, 1.0f, 0.0f},
                                                                   {Qt::Key_Right, 1.0f, 0.0f},
                                                                   {Qt::Key_W, 0.0f, -1.0f},
                                                                   {Qt::Key_Up, 0.0f, -1.0f},
                                                                   {Qt::Key_S, 0.0f, 1.0f},
                                                                   {Qt::Key_Down, 0.0f, 1.0f}}};
  for (const auto &[key, dx, dy] : moveKeys)
  {
    auto *shortcut = new QShortcut(QKeySequence(key), parent);
    connect(shortcut, &QShortcut::activated, [move, dx = dx, dy = dy]() { move(dx, dy, 1.0f); });
    auto *altShortcut = new QShortcut(QKeySequence(Qt::AltModifier | key), parent);
    connect(altShortcut, &QShortcut::activated, [move, dx = dx, dy = dy, altStepFactor]() { move(dx, dy, altStepFactor); });
  }

  connect(scStepPlus, &QShortcut::activated, [this]() { m_Controls.spnBxStepWidth->setValue(m_Controls.spnBxStepWidth->value() + 5); });
  connect(scStepMinus, &QShortcut::activated, [this]() { m_Controls.spnBxStepWidth->setValue(m_Controls.spnBxStepWidth->value() - 5); });
  connect(scRotatePlus, &QShortcut::activated, [this]() { m_Controls.rotationBox->setValue(m_Controls.rotationBox->value()*1.1); });
  connect(scRotateMinus, &QShortcut::activated, [this]() { m_Controls.rotationBox->setValue(m_Controls.rotationBox->value()*0.9); });

  // Spacing / Origin / Direction
  m_Controls.tblDirection->horizontalHeader()->setStretchLastSection(true);
  m_Controls.tblDirection->verticalHeader()->setDefaultSectionSize(22);

  connect(m_Controls.btnApplySpacing, &QPushButton::clicked, this, &m2Position::ApplySpacing);
  connect(m_Controls.btnApplyOrigin,  &QPushButton::clicked, this, &m2Position::ApplyOrigin);
  connect(m_Controls.btnRefreshGeometry, &QPushButton::clicked, this, &m2Position::RefreshGeometryInfo);
}

void m2Position::OnSelectionChanged(berry::IWorkbenchPart::Pointer /*source*/,
                                    const QList<mitk::DataNode::Pointer> &nodes)
{
  foreach (mitk::DataNode::Pointer node, nodes)
  {
    if (node.IsNotNull())
    {
      auto *d = node->GetData();
      if (dynamic_cast<mitk::Image *>(d) || dynamic_cast<mitk::MultiLabelSegmentation *>(d))
      {
        RefreshGeometryInfo();
        return;
      }
    }
  }
}

// ─── Geometry helpers ────────────────────────────────────────────────────────

namespace
{
  /// The data a position operation acts on: an image or a segmentation, otherwise nullptr.
  mitk::BaseData *GetPositionedData(const mitk::DataNode *node)
  {
    if (node == nullptr)
      return nullptr;
    auto *data = node->GetData();
    if (dynamic_cast<mitk::Image *>(data) || dynamic_cast<mitk::MultiLabelSegmentation *>(data))
      return data;
    return nullptr;
  }

  /// Adds data and every object that carries its own copy of its geometry. A segmentation's
  /// group images hold cloned geometries, and the 2D mapper reslices each group with its own, so
  /// transforming only the segmentation (or only group 0) leaves the label overlay behind. A
  /// spectrum image owns its mask, index, shift and cached normalization images; they are not
  /// always in the data storage, but they are shown later and must line up with the image.
  void CollectData(mitk::BaseData *data, std::vector<mitk::BaseData *> &out)
  {
    if (data == nullptr || std::find(out.begin(), out.end(), data) != out.end())
      return;
    out.push_back(data);

    if (auto *segmentation = dynamic_cast<mitk::MultiLabelSegmentation *>(data))
      for (unsigned int group = 0; group < segmentation->GetNumberOfGroups(); ++group)
        CollectData(segmentation->GetGroupImage(group), out);

    if (auto *spectrumImage = dynamic_cast<m2::SpectrumImage *>(data))
    {
      CollectData(spectrumImage->GetMultilabelSegmentation(), out);
      CollectData(spectrumImage->GetIndexImage(), out);
      CollectData(spectrumImage->GetShiftImage(), out);
      CollectData(spectrumImage->GetPoints(), out);
      for (auto &entry : spectrumImage->GetNormalizationImages())
        CollectData(entry.second, out);
    }
  }
} // namespace

std::vector<mitk::BaseData *> m2Position::CollectAlignedData(mitk::DataNode *node) const
{
  std::vector<mitk::BaseData *> result;
  CollectData(GetPositionedData(node), result);

  auto pred = mitk::NodePredicateOr::New(mitk::TNodePredicateDataType<mitk::Image>::New(),
                                         mitk::TNodePredicateDataType<mitk::MultiLabelSegmentation>::New());
  auto derivedNodes = GetDataStorage()->GetDerivations(node, pred);
  for (const auto &derivedNode : *derivedNodes)
    CollectData(derivedNode->GetData(), result);
  return result;
}

void m2Position::ModifySelectedGeometries(const GeometryModifier &modify)
{
  // A geometry can be reached from several selected nodes (an image selected together with its
  // mask) or be shared by several data objects; it must be modified exactly once.
  std::set<mitk::BaseGeometry *> modified;
  bool any = false;

  for (const auto &node : this->GetDataManagerSelection())
  {
    if (GetPositionedData(node) == nullptr)
      continue;

    for (auto *data : CollectAlignedData(node))
    {
      auto *timeGeometry = data->GetTimeGeometry();
      if (timeGeometry == nullptr)
        continue;
      for (mitk::TimeStepType step = 0; step < timeGeometry->CountTimeSteps(); ++step)
      {
        auto geometry = timeGeometry->GetGeometryForTimeStep(step);
        if (geometry.IsNotNull() && modified.insert(geometry.GetPointer()).second)
          modify(node, geometry);
      }
      timeGeometry->UpdateBoundingBox();
      data->Modified();
    }
    node->Modified();
    any = true;
  }

  if (!any)
    return;
  if (m_Controls.chkAutoFitView->isChecked())
    mitk::RenderingManager::GetInstance()->InitializeViewsByBoundingObjects(this->GetDataStorage());
  RequestRenderWindowUpdate();
  RefreshGeometryInfo();
}

void m2Position::TransformSelection(const std::function<void(vtkTransform *)> &buildTransform,
                                    bool aroundSharedCenter)
{
  std::vector<mitk::DataNode *> nodes;
  for (const auto &node : this->GetDataManagerSelection())
    if (GetPositionedData(node) != nullptr)
      nodes.push_back(node);
  if (nodes.empty())
    return;

  mitk::Point3D sharedCenter;
  sharedCenter.Fill(0.0);
  for (auto *node : nodes)
  {
    const auto center = GetPositionedData(node)->GetGeometry()->GetCenter();
    for (int i = 0; i < 3; ++i)
      sharedCenter[i] += center[i] / nodes.size();
  }

  // The operation is defined in world coordinates around a centre and post-composed with each
  // index-to-world transform, so it acts the same whatever rotation or mirroring the image
  // already carries.
  std::map<const mitk::DataNode *, vtkSmartPointer<vtkMatrix4x4>> worldTransforms;
  for (auto *node : nodes)
  {
    const auto center = aroundSharedCenter ? sharedCenter : GetPositionedData(node)->GetGeometry()->GetCenter();
    auto transform = vtkSmartPointer<vtkTransform>::New();
    transform->PostMultiply();
    transform->Translate(-center[0], -center[1], -center[2]);
    buildTransform(transform);
    transform->Translate(center[0], center[1], center[2]);
    worldTransforms[node] = transform->GetMatrix();
  }

  ModifySelectedGeometries([&worldTransforms](const mitk::DataNode *node, mitk::BaseGeometry *geometry) {
    geometry->Compose(worldTransforms.at(node));
  });
}

// ─── Spacing ─────────────────────────────────────────────────────────────────

void m2Position::ApplySpacing()
{
  mitk::Vector3D spacing;
  spacing[0] = m_Controls.spnSpacingX->value();
  spacing[1] = m_Controls.spnSpacingY->value();
  spacing[2] = m_Controls.spnSpacingZ->value();

  ModifySelectedGeometries([&spacing](const mitk::DataNode *, mitk::BaseGeometry *geometry) {
    geometry->SetSpacing(spacing);
  });
}

// ─── Origin ──────────────────────────────────────────────────────────────────

void m2Position::ApplyOrigin()
{
  mitk::Point3D origin;
  origin[0] = m_Controls.spnOriginX->value();
  origin[1] = m_Controls.spnOriginY->value();
  origin[2] = m_Controls.spnOriginZ->value();

  ModifySelectedGeometries([&origin](const mitk::DataNode *, mitk::BaseGeometry *geometry) {
    geometry->SetOrigin(origin);
  });
}

// ─── Geometry info refresh ────────────────────────────────────────────────────

void m2Position::RefreshGeometryInfo()
{
  QList<mitk::DataNode::Pointer> nodes = this->GetDataManagerSelection();
  mitk::BaseGeometry *geo = nullptr;
  for (auto node : nodes)
  {
    if (auto *data = GetPositionedData(node))
    {
      geo = data->GetGeometry();
      break;
    }
  }

  if (!geo)
    return;
  const auto &sp = geo->GetSpacing();
  m_Controls.spnSpacingX->setValue(sp[0]);
  m_Controls.spnSpacingY->setValue(sp[1]);
  m_Controls.spnSpacingZ->setValue(sp[2]);

  const auto &orig = geo->GetOrigin();
  m_Controls.spnOriginX->setValue(orig[0]);
  m_Controls.spnOriginY->setValue(orig[1]);
  m_Controls.spnOriginZ->setValue(orig[2]);

  // Direction matrix: columns are unit world directions of image axes I, J, K
  const auto *mat = geo->GetIndexToWorldTransform()->GetMatrix().GetVnlMatrix().data_block();
  // mat is row-major 3x3: mat[row*3 + col]
  for (int col = 0; col < 3; ++col)
  {
    double len = 0.0;
    for (int row = 0; row < 3; ++row)
      len += mat[row * 3 + col] * mat[row * 3 + col];
    len = std::sqrt(len);
    if (len < 1e-10) len = 1.0;
    for (int row = 0; row < 3; ++row)
    {
      auto *item = new QTableWidgetItem(QString::number(mat[row * 3 + col] / len, 'f', 6));
      item->setTextAlignment(Qt::AlignCenter);
      m_Controls.tblDirection->setItem(row, col, item);
    }
  }
  m_Controls.tblDirection->resizeColumnsToContents();
}

// ─── Move / Mirror / Rotate ──────────────────────────────────────────────────

void m2Position::Move(std::array<float, 2> vec)
{
  TransformSelection([vec](vtkTransform *t) { t->Translate(vec[0], vec[1], 0.0); }, false);
}

void m2Position::Mirror(int w)
{
  // Reflect across the world axis about each image's own centre, so the image flips in place
  // as seen in the view, independent of how it is rotated.
  TransformSelection([w](vtkTransform *t) { t->Scale(w == 0 ? -1.0 : 1.0, w == 1 ? -1.0 : 1.0, 1.0); }, false);
}

void m2Position::Rotate(float angleDeg)
{
  TransformSelection([angleDeg](vtkTransform *t) { t->RotateWXYZ(angleDeg, 0.0, 0.0, 1.0); },
                     !m_Controls.chkRotateLocally->isChecked());
}
