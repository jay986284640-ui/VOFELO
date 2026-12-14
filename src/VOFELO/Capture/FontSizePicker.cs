using System;
using System.Windows;
using System.Windows.Controls;
namespace VOFELO;
internal sealed class FontSizePicker : Button
{
    private int selectedSize=24;
    public event EventHandler? SelectionChanged;
    public int SelectedSize
    {
        get=>selectedSize;
        set
        {
            if(selectedSize==value)return;selectedSize=value;Refresh();SelectionChanged?.Invoke(this,EventArgs.Empty);
        }
    }
    public FontSizePicker()
    {
        Style=(Style)Application.Current.FindResource(typeof(Button));
        Padding=new Thickness(7);Margin=new Thickness(2);Focusable=false;ToolTip=UiText.Get("文字 / 编号字号");
        ContextMenu=new ContextMenu { ItemContainerStyle=(Style)Application.Current.FindResource("DropdownMenuItem") };
        foreach(int size in new[] {12,16,20,24,28,32,40,48,64})
        {
            var item=new MenuItem { Header=size.ToString(),Tag=size,IsCheckable=false,Style=(Style)Application.Current.FindResource("DropdownMenuItem") };
            item.Click+=(_,_)=>SelectedSize=size;ContextMenu.Items.Add(item);
        }
        Click+=(_,_)=> { ContextMenu.PlacementTarget=this;ContextMenu.Placement=System.Windows.Controls.Primitives.PlacementMode.Bottom;ContextMenu.IsOpen=true; };
        System.Windows.Automation.AutomationProperties.SetName(this,UiText.Get("字号"));Refresh();
    }
    private void Refresh()
    {
        Content=Icons.ButtonText(this,selectedSize+" px");
        if(ContextMenu!=null)foreach(MenuItem item in ContextMenu.Items)item.IsChecked=(int)item.Tag==selectedSize;
    }
}
