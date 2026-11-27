"""ROS 2 Jazzy launch file to play a gitam-campus-dataset MCAP/DB3 bag with optional RViz2."""

from launch import LaunchDescription
from launch.actions import DeclareLaunchArgument, ExecuteProcess
from launch.conditions import IfCondition
from launch.substitutions import LaunchConfiguration, PathJoinSubstitution
from launch_ros.actions import Node


def generate_launch_description():
    bag_path = LaunchConfiguration("bag_path")
    rate = LaunchConfiguration("rate")
    loop = LaunchConfiguration("loop")
    rviz = LaunchConfiguration("rviz")
    rviz_cfg = LaunchConfiguration("rviz_config")

    return LaunchDescription([
        DeclareLaunchArgument("bag_path", description="Path to drive ros2_mcap/ or .db3 folder"),
        DeclareLaunchArgument("rate", default_value="1.0", description="Playback rate multiplier"),
        DeclareLaunchArgument("loop", default_value="false", description="Loop playback"),
        DeclareLaunchArgument("rviz", default_value="false", description="Launch RViz2"),
        DeclareLaunchArgument(
            "rviz_config",
            default_value="ros2/rviz/gitam_dataset.rviz",
            description="RViz2 configuration file",
        ),
        ExecuteProcess(
            cmd=["ros2", "bag", "play", bag_path, "--rate", rate, "--clock"],
            output="screen",
        ),
        Node(
            package="rviz2",
            executable="rviz2",
            arguments=["-d", rviz_cfg],
            condition=IfCondition(rviz),
            output="screen",
        ),
    ])
